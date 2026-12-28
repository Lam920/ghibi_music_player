#include "display_manager.h"
#include "../IPC/bus_client.h"
#include "../IPC/ipc_protocol.h"

/* Forward declarations */
static sm_status_t DisplayManager_Gif(Fsm *fsm, ipc_event_t *evt);
static sm_status_t DisplayManager_Calender(Fsm *fsm, ipc_event_t *evt);

#define FB_DEV         "/dev/fb0"
#define MIN_FPS        25
#define MAGIC          "ANIM"
#define GHIBLI_GIF_DIR "/opt/ghibli_gif"
#define MAX_GIFS       64

/* Color format: Enable for BGR565 displays (e.g., ST7789 1.54" 240x240) */
#ifndef USE_BGR565
#define USE_BGR565     0  /* Set to 1 for BGR565 displays, 0 for RGB565 (standard) */
#endif

/* Array-based GIF storage for O(1) access */
static GhibliGif gif_array[MAX_GIFS];
static int       gif_count = 0;
static volatile sig_atomic_t g_running = 1;

DisplayManager_t g_display_manager;

/********************* GIF array helpers *********************/
static void get_ghibli_gifs(void)
{
    DIR           *dir;
    struct dirent *entry;

    dir = opendir(GHIBLI_GIF_DIR);
    if (!dir) {
        perror("opendir");
        return;
    }

    gif_count = 0;
    while ((entry = readdir(dir)) != NULL && gif_count < MAX_GIFS) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;

        gif_array[gif_count].index = gif_count;
        snprintf(gif_array[gif_count].path, sizeof(gif_array[gif_count].path),
                 "%s", entry->d_name);
        gif_count++;
    }
    closedir(dir);
}

static void print_ghibli_gifs(void)
{
    int i;
    for (i = 0; i < gif_count; i++) {
        printf("  [%d] %s\n", gif_array[i].index, gif_array[i].path);
    }
}

static bool check_gif_exists(const char *name)
{
    int i;
    for (i = 0; i < gif_count; i++) {
        if (strcmp(gif_array[i].path, name) == 0)
            return true;
    }
    return false;
}

static int find_gif_index(const char *name)
{
    int i;
    for (i = 0; i < gif_count; i++) {
        if (strcmp(gif_array[i].path, name) == 0)
            return i;
    }
    return -1;
}

/* ── signal & cleanup ────*/

static void sig_handler(int sig)
{
    (void)sig;
    g_running = 0;
}

static void cleanup_bus(void) {
    if (g_display_manager.bus_fd >= 0) {
        bus_disconnect(g_display_manager.bus_fd);
        g_display_manager.bus_fd = -1;
    }
}

void DisplayManager_init(DisplayManager_t *dm) {
    memset(dm, 0, sizeof(DisplayManager_t));
    int flags;

    /* Connect to event bus */
    dm->bus_fd = bus_connect(5);
    if (dm->bus_fd < 0) {
        LOG_ERR("Failed to connect to event bus");
        exit(1);
    }

    /* Make it non-blocking for polling */
    flags = fcntl(dm->bus_fd, F_GETFL, 0);
    fcntl(dm->bus_fd, F_SETFL, flags | O_NONBLOCK);
    LOG_INFO("Connected to event bus");

    /* open framebuffer once (reused across GIF switches) */
    dm->fbfd = open(FB_DEV, O_RDWR);
    if (dm->fbfd < 0) { 
        LOG_ERR("open fb"); 
        cleanup_bus(); 
        exit(1);
    }
    ioctl(dm->fbfd, FBIOGET_FSCREENINFO, &dm->finfo);
    dm->fbmem = mmap(NULL, dm->finfo.smem_len,
                 PROT_READ|PROT_WRITE, MAP_SHARED, dm->fbfd, 0);

    if (dm->fbmem == MAP_FAILED) 
    {
        LOG_ERR("mmap fb");
        close(dm->fbfd);
        cleanup_bus();
        exit(1);
    }

    dm->mode = MODE_GIF;  /* default mode */
    pthread_mutex_init(&dm->dm_mutex, NULL);
    dm->render_stop = 0;
}


static void publish_gif_changed(int idx)
{
    ipc_event_t evt;
    bus_evt_init(&evt, EVT_GIF_CHANGED);

    gif_changed_payload_t *payload = EVT_PAYLOAD(&evt, gif_changed_payload_t);
    payload->gif_index = idx;
    strncpy(payload->gif_name, gif_array[idx].path, sizeof(payload->gif_name) - 1);
    payload->gif_name[sizeof(payload->gif_name) - 1] = '\0';
    evt.payload_len = sizeof(gif_changed_payload_t);

    if (bus_publish(g_display_manager.bus_fd, &evt) == 0) {
        printf("[play_gif] Published EVT_GIF_CHANGED: %s (idx=%d)\n",
               payload->gif_name, idx);
    } else {
        fprintf(stderr, "[play_gif] Failed to publish GIF change event\n");
    }
}

static void open_and_mmap_gif(DisplayManager_t *dm, int idx) {
    int             fd;
    struct stat     st;
    const uint8_t  *data;
    const GifHeader *hdr;

    memset(dm->gif_info.gif_path, 0, sizeof(dm->gif_info.gif_path));
    snprintf(dm->gif_info.gif_path, sizeof(dm->gif_info.gif_path), "%s/%s",
             GHIBLI_GIF_DIR, gif_array[idx].path);

    fd = open(dm->gif_info.gif_path, O_RDONLY);
    if (fd < 0) { 
        perror("open bin"); 
        return; 
    }

    fstat(fd, &st);
    data = mmap(NULL, st.st_size, PROT_READ, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED) { 
        perror("mmap bin"); 
        close(fd); 
        return; 
    }

    hdr = (const GifHeader *)data;
    if (memcmp(hdr->magic, MAGIC, 4) != 0) {
        fprintf(stderr, "Invalid format: %s\n", dm->gif_info.gif_path);
        munmap((void *)data, st.st_size);
        close(fd);
        return;
    }

    printf("[play_gif] Playing: %s (%ux%u, %u frames @ %u fps)\n",
           gif_array[idx].path,
           hdr->width, hdr->height, hdr->nframes, hdr->fps);
    madvise((void *)data, st.st_size, POSIX_MADV_SEQUENTIAL);

    dm->gif_info.gif_fd = fd;
    dm->gif_info.gif_data = data;
    dm->gif_info.gif_size = st.st_size;
    dm->gif_info.frame_idx = 0;
}

void* render_thread_handler(void* arg) {
    DisplayManager_t    *dm = (DisplayManager_t *)arg;
    const GifHeader     *hdr;
    const uint8_t       *frames_start;
    uint32_t             frame_stride;
    long                 min_ns = 1000000000L / MIN_FPS;

    LOG_INFO("Render thread started");

    pthread_mutex_lock(&dm->dm_mutex);
    int gif_idx = dm->gif_info.current_gif_idx;
    pthread_mutex_unlock(&dm->dm_mutex);

    open_and_mmap_gif(dm, gif_idx);
    if (!dm->gif_info.gif_data) {
        LOG_ERR("Failed to load initial GIF");
        return NULL;
    }

    hdr          = (const GifHeader *)dm->gif_info.gif_data;
    frame_stride = sizeof(uint16_t) + hdr->frame_size;
    frames_start = dm->gif_info.gif_data + sizeof(GifHeader);
    clock_gettime(CLOCK_MONOTONIC, &dm->next_frame_time);

    while (!dm->render_stop) {
        pthread_mutex_lock(&dm->dm_mutex);
        int reload = dm->gif_info.reload;
        pthread_mutex_unlock(&dm->dm_mutex);

        if (reload) {
            munmap((void *)dm->gif_info.gif_data, dm->gif_info.gif_size);
            close(dm->gif_info.gif_fd);

            pthread_mutex_lock(&dm->dm_mutex);
            dm->gif_info.reload = 0;
            gif_idx = dm->gif_info.current_gif_idx;
            pthread_mutex_unlock(&dm->dm_mutex);

            open_and_mmap_gif(dm, gif_idx);
            if (!dm->gif_info.gif_data) {
                LOG_ERR("Failed to reload GIF idx=%d, keeping current", gif_idx);
                continue;
            }

            hdr          = (const GifHeader *)dm->gif_info.gif_data;
            frame_stride = sizeof(uint16_t) + hdr->frame_size;
            frames_start = dm->gif_info.gif_data + sizeof(GifHeader);
            clock_gettime(CLOCK_MONOTONIC, &dm->next_frame_time);
        }

        /* Render one frame */
        const uint8_t *fp = frames_start + dm->gif_info.frame_idx * frame_stride;
        uint16_t delay_ms;
        long     delay_ns;

        memcpy(&delay_ms, fp, sizeof(uint16_t));
        memcpy(dm->fbmem, fp + sizeof(uint16_t), hdr->frame_size);

#if USE_BGR565
        convert_frame_to_bgr((uint16_t *)dm->fbmem, hdr->width * hdr->height);
#endif

        delay_ns = delay_ms * 1000000L;
        if (delay_ns < min_ns) delay_ns = min_ns;

        dm->next_frame_time.tv_nsec += delay_ns;
        while (dm->next_frame_time.tv_nsec >= 1000000000L) {
            dm->next_frame_time.tv_nsec -= 1000000000L;
            dm->next_frame_time.tv_sec++;
        }
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &dm->next_frame_time, NULL);

        dm->gif_info.frame_idx = (dm->gif_info.frame_idx + 1) % hdr->nframes;
    }

    munmap((void *)dm->gif_info.gif_data, dm->gif_info.gif_size);
    close(dm->gif_info.gif_fd);

    return NULL;
}


void* calender_thread_handler(void* arg) {
    DisplayManager_t *dm = (DisplayManager_t *)arg;
    struct timespec   next;

    LOG_INFO("Calendar render thread started");
    clock_gettime(CLOCK_MONOTONIC, &next);

    while (!dm->render_stop) {
        resync_rtc_if_needed();
        render_calendar_frame(dm->fbmem);

        next.tv_nsec += CALENDAR_TICK_NS;
        while (next.tv_nsec >= 1000000000L) {
            next.tv_nsec -= 1000000000L;
            next.tv_sec++;
        }
        clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &next, NULL);
    }

    LOG_INFO("Calendar render thread exiting");
    return NULL;
}

static sm_status_t DisplayManager_Gif(Fsm *fsm, ipc_event_t *evt){
    sm_status_t status;
    DisplayManager_t *dm = GET_DM_FROM_FSM(fsm);
    switch(evt->type) {
        case SM_ENTRY_SIG:
            LOG_INFO("Entering GIF mode");
            uint64_t mask = EVT_MASK(EVT_BTN_UP) | EVT_MASK(EVT_BTN_DOWN) | EVT_MASK(EVT_GIF_TO_CALENDAR);
            bus_subscribe(dm->bus_fd, mask);
            publish_gif_changed(dm->gif_info.current_gif_idx);
            pthread_create(&dm->render_thread, NULL, render_thread_handler, dm);
            status = SM_HANDLED;
            break;
        case SM_EXIT_SIG:
            LOG_INFO("Exiting GIF mode");
            dm->render_stop = 1;
            pthread_join(dm->render_thread, NULL);
            bus_subscribe(dm->bus_fd, 0);  /* Unsubscribe from all events */
            dm->render_stop = 0;
            status = SM_HANDLED;
            break;
        case EVT_BTN_UP:
            LOG_INFO("Button UP pressed - Next GIF");
            pthread_mutex_lock(&dm->dm_mutex);
            dm->gif_info.current_gif_idx = (dm->gif_info.current_gif_idx + 1) % gif_count;
            dm->gif_info.reload = 1;
            pthread_mutex_unlock(&dm->dm_mutex);
            publish_gif_changed(dm->gif_info.current_gif_idx);
            status = SM_HANDLED;
            break;
        case EVT_BTN_DOWN:
            LOG_INFO("Button DOWN pressed - Previous GIF");
            pthread_mutex_lock(&dm->dm_mutex);
            dm->gif_info.current_gif_idx = (dm->gif_info.current_gif_idx - 1 + gif_count) % gif_count;
            dm->gif_info.reload = 1;
            pthread_mutex_unlock(&dm->dm_mutex);
            publish_gif_changed(dm->gif_info.current_gif_idx);
            status = SM_HANDLED;
            break;
        case EVT_GIF_TO_CALENDAR:
            LOG_INFO("Switching to Calendar mode");
            status = TRAN(fsm, DisplayManager_Calender);

            break;
        default:
            status = SM_IGNORED;
            break;
    }

    return status;
}

static sm_status_t DisplayManager_Calender(Fsm *fsm, ipc_event_t *evt){
    sm_status_t status;
    DisplayManager_t *dm = GET_DM_FROM_FSM(fsm);
    switch(evt->type) {
        case SM_ENTRY_SIG:
            LOG_INFO("Entering CALENDER mode");
            uint64_t mask = EVT_MASK(EVT_CALENDAR_TO_GIF);
            bus_subscribe(dm->bus_fd, mask);
            pthread_create(&dm->render_thread, NULL, calender_thread_handler, dm);
            status = SM_HANDLED;
            break;
        case SM_EXIT_SIG:
            LOG_INFO("Exiting CALENDER mode");
            dm->render_stop = 1;
            pthread_join(dm->render_thread, NULL);
            bus_subscribe(dm->bus_fd, 0);
            dm->render_stop = 0;
            status = SM_HANDLED;
            break;
        case EVT_CALENDAR_TO_GIF:
            LOG_INFO("Switching to GIF mode");
            status = TRAN(fsm, DisplayManager_Gif);
            break;
        default:
            status = SM_IGNORED;
            break;
    }
    return status;
}

static void poll_events()
{
    ipc_event_t evt;
    ssize_t n;

    if (g_display_manager.bus_fd < 0)
        return;

    /* Try to receive all events */
    while (1) { 
        n = recv(g_display_manager.bus_fd, &evt, sizeof(evt), 0);
        if (n < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                return;  /* No events available */
            /* Connection error */
            LOG_ERR("Lost connection to event bus");
            cleanup_bus();
            g_running = 0;
            return;
        }

        if (n == 0) {
            /* Bus closed */
            LOG_ERR("Event bus closed connection");
            cleanup_bus();
            g_running = 0;
            return;
        }

        // Skip invalid events, not push into queue
        if ((size_t)n != sizeof(evt)) {
            LOG_ERR("Incomplete event received");
            continue;
        }

        if (evt.magic != IPC_MAGIC) {
            LOG_ERR("Invalid event magic");
            continue;
        }

        /* Push event to queue */
        evt_queue_push(&g_display_manager.evt_queue, evt);
    }
}

int main(int argc, char *argv[])
{
    struct sigaction sa;
    DisplayManager_t* dm = &g_display_manager;
    /* Initialize display manager */
    DisplayManager_init(dm);

    /* signal setup */
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = sig_handler;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGINT,  &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    /* Get GIFs from directory */
    get_ghibli_gifs();
    print_ghibli_gifs();

    Fsm_ctor(&dm->fsm, DisplayManager_Gif);
    Fsm_init(&dm->fsm);

    while (g_running) {
        fd_set rset;
        FD_ZERO(&rset);
        FD_SET(dm->bus_fd, &rset);
        struct timeval tv = { .tv_sec = 0, .tv_usec = 100000 }; /* 100ms max */

        int r = select(dm->bus_fd + 1, &rset, NULL, NULL, &tv);
        if (r < 0 && errno != EINTR)
            break;

        if (r > 0) {
            poll_events();
            while (!evt_queue_is_empty(&dm->evt_queue)) {
                ipc_event_t evt;
                evt_queue_pop(&dm->evt_queue, &evt);
                Fsm_dispatch(&dm->fsm, &evt);
            }
        }
    }

    /* Cleanup on exit */
    dm->render_stop = 1;
    pthread_join(dm->render_thread, NULL);
    munmap(dm->fbmem, dm->finfo.smem_len);
    close(dm->fbfd);
    cleanup_bus();
    LOG_INFO("Exiting");
    return 0;
}
