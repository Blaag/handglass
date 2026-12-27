# HAndglass

A 320×240 touchscreen Home Assistant dashboard for the **M5Stack CoreS3 K128**, built with ESPHome. Carry it around on battery, swipe between live readings, and switch between Graphic and three Braille-chart Terminal styles.

![HAndglass demo: Burn and Crumble reveal hourly weather and Powerwall, followed by Model Y, Terminal Xcel Live, and Amber thermostat history](media/showcase.gif)

**[Watch the demo with sound](https://raw.githubusercontent.com/Blaag/handglass/main/media/showcase.mp4)** · **[Every screen](media/gallery.md)** · **[Animation gallery](media/effects.md)**

## On the handheld

- **Home:** Live grid import/export, solar production and forecast, house load, 30-second Xcel demand averages, and separate 30-day electricity and gas views.
- **Weather:** Current conditions, hourly temperature/wind/gusts, and a five-day outlook.
- **Batteries:** 24-hour charge charts with Powerwall charge/discharge kW, Bluetti AC input/output watts, or Model Y miles driven, plus the handheld's own battery estimate in Settings.
- **Thermostats:** Room temperature, setpoint, HVAC activity, history, and optional tap controls. Swipes navigate; thermostat controls require a tap, a live connection and Home Assistant state feedback.
- **Display:** Graphic, Terminal Color, Amber, and Green. Clear effects, Reveal, Plotter, and Phosphor Wake can be configured independently.

Swipe left or right for screens and up or down for tabs. Tap the top-right header to open Settings. The dashboard enters a labeled demo when it can't connect to Home Assistant; demo mode cannot send thermostat commands.

## Install

1. Copy `secrets.yaml.example` to `secrets.yaml`. Set your 2.4 GHz Wi-Fi credentials and create separate values for `api_key` (`openssl rand -base64 32`) and `ota_password` (`openssl rand -hex 24`). Keep `secrets.yaml` local.
2. In `handglass.yaml`, set your timezone, forecast location and thermostat entity IDs. Edit `home-entities.yaml` to map the example sensor IDs to your Home Assistant entities. For solar estimates, set the array sizes, inverter limit, tilt and derate; the included forecast models east/west faces. See [Home Assistant data](examples/README.md) for units and history inputs.
3. Plug the CoreS3 in with a data-capable USB-C cable. Follow [M5Stack's download-mode instructions](https://docs.m5stack.com/en/core/CoreS3#download-mode) if necessary, then build and flash from the repo root:

   ```sh
   uv run --no-project --python 3.14 --with 'esphome==2026.12.2' esphome run handglass.yaml
   ```

4. Add **HAndglass** under **Settings → Devices & services → ESPHome** in Home Assistant. The default mDNS name is `handglass.local`. Wireless updates use the same command with `--device OTA` after the first flash.

Thermostat commands are disabled by default. To enable them, set `enable_thermostat_control: 'true'` and enable **Allow the device to perform Home Assistant actions** in the ESPHome integration. The UI and weather forecast assume Fahrenheit. `cores3-assist.yaml` is an optional firmware entry point for a push-to-talk button with an existing Home Assistant Assist pipeline.

Hardware configuration draws on [M5Stack's CoreS3 Base BSP](https://github.com/m5stack/esphome-yaml/blob/69e33e1daa1d5cf9f9ad8907ddb536a7c777e4fb/examples/kit/cores3-base-bsp.factory.yaml). See [third-party notices](THIRD_PARTY_NOTICES.md).

## Regenerate the media

On macOS or Linux, install [uv](https://docs.astral.sh/uv/), a native C++ toolchain, Ninja, and FFmpeg with `libx264`. The first build downloads ESPHome and the fonts declared by the firmware. No hardware, credentials, or running Home Assistant instance is needed.

```sh
uv run --no-project --python 3.14 --with-requirements tools/render/requirements.txt python tools/render/render.py
```

Add `--only terminal-amber-home` or `--only graphic-flame-effect` to render one named asset. Add `--only showcase` for the GIF and scored MP4. The renderer uses ESPHome's native host target to compile the firmware's C++ drawing, fonts and effects code, with synthetic readings, a fixed clock and seeded animation. It captures 320×240 RGB565-equivalent colors and scales output to 640×480 with nearest-neighbor. Animation timing is simulated; the clips aren't a hardware frame-rate benchmark. The showcase soundtrack is synthesized from the original score in `tools/render/soundtrack.py`.
