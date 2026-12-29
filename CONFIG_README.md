# Music Player Configuration

The Ghibli Music Player now uses a configuration file for mapping GIF names to WAV music files, making it easy to customize without recompilation.

## Configuration File Location

```
/opt/config/gif_to_wave.conf
```

## File Format

The configuration file uses a simple key-value format:

```
gif_name=music_file.wav
```

### Rules:
- One mapping per line
- Lines starting with `#` are comments
- Empty lines are ignored
- Whitespace around `=` is automatically trimmed
- GIF names must match those used by display_manager
- WAV files must be located in `/opt/ghibli_music/`

## Example Configuration

See `gif_to_wave.conf.example` for a complete example:

```bash
# Example mappings
totoro=porco_rosso.wav
haku=haku.wav
sophie=sophie.wav
sosuke=sosuke.wav
solider=solider.wav
```

## Setup Instructions

1. **Copy the example config to the system location:**
   ```bash
   sudo mkdir -p /opt/config
   sudo cp gif_to_wave.conf.example /opt/config/gif_to_wave.conf
   ```

2. **Edit the configuration as needed:**
   ```bash
   sudo nano /opt/config/gif_to_wave.conf
   ```

3. **Restart the music player daemon:**
   ```bash
   sudo systemctl restart music_player
   # or
   sudo killall music_player && ./music_player/music_player &
   ```

## Adding New Mappings

1. Add your WAV file to `/opt/ghibli_music/`
2. Add a mapping line to `/opt/config/gif_to_wave.conf`
3. Restart the music_player daemon

## Troubleshooting

- **"Cannot open config file"**: Ensure `/opt/config/gif_to_wave.conf` exists and has read permissions
- **"No valid mappings found"**: Check file format and ensure there are non-comment lines
- **"No music mapping found for: gif_name"**: The GIF name from display_manager is not in the config file
- Check daemon logs for parsing errors and warnings

## Benefits

✓ No recompilation needed to change music mappings  
✓ Easy to add/remove GIF-music pairs  
✓ Professional daemon-style configuration  
✓ Supports comments for documentation  
✓ Dynamic memory allocation for unlimited mappings  
