#ifndef DISPLAY_MANAGER_H
#define DISPLAY_MANAGER_H
#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <signal.h>
#include <time.h>
#include <errno.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <stdint.h>
#include <sys/types.h>
#include <stdbool.h>
#include <dirent.h>
#include <linux/fb.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <pthread.h>

#include "text_util.h"
#include "rtc.h"

#include "../IPC/evt_queue.h"
#include "../IPC/sm.h"

/* ── logging ───────────────────────────────────────────────────────────────*/
#define LOG_TAG     "[display_manager]"

#define LOG_INFO(fmt, ...)  fprintf(stdout, LOG_TAG " " fmt "\n", ##__VA_ARGS__)
#define LOG_WARN(fmt, ...)  fprintf(stderr, LOG_TAG " WARN: " fmt "\n", ##__VA_ARGS__)
#define LOG_ERR(fmt, ...)   fprintf(stderr, LOG_TAG " ERR: "  fmt "\n", ##__VA_ARGS__)

typedef struct {
    char     magic[4];
    uint32_t nframes;
    uint16_t width;
    uint16_t height;
    uint16_t fps;
    uint32_t frame_size;  /* bytes of pixel data per frame */
} __attribute__((packed)) GifHeader;

typedef struct {
    int  index;
    char path[64];
} GhibliGif;

/* ── display mode ──────────────────────────────────────────────────────────*/

typedef enum {
    MODE_GIF      = 0,
    MODE_CALENDAR = 1
} DisplayMode_t;

#define CALENDAR_TICK_NS    (500000000L)        /* redraw clock every 500 ms            */

struct gif_info {
    int current_gif_idx;
    int gif_fd;
    char gif_path[256];
    const uint8_t  *gif_data;
    size_t         gif_size;
    uint32_t       frame_idx;
    volatile int reload;
};
typedef struct {
    Fsm fsm;
    evt_queue_t evt_queue;
    int bus_fd;
    DisplayMode_t mode;
    int fbfd;
    struct fb_fix_screeninfo finfo;
    uint16_t *fbmem;
    struct gif_info gif_info;
    struct timespec next_frame_time;
    pthread_t       render_thread;
    pthread_mutex_t dm_mutex;
    volatile int    render_stop;
} DisplayManager_t;


void DisplayManager_init(DisplayManager_t *dm);


/* Get pointer to outer struct from embedded Fsm pointer */
#define GET_DM_FROM_FSM(fsm_ptr) \
    ((DisplayManager_t *)((char *)(fsm_ptr) - offsetof(DisplayManager_t, fsm)))


#endif /* DISPLAY_MANAGER_H */