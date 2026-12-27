# esphome-sdpro

ESPHome firmware for the SD Pro "Smart Weather Clock" (ESP8266, 240x240 ST7789
display). It shows dashboards from the
[geekmagic-hacs](https://github.com/adrienbrault/geekmagic-hacs) Home Assistant
integration without writing them to flash.

The `geekmagic_frame` component emulates the part of the SmallTV Ultra HTTP API
that geekmagic-hacs uses. Each JPEG is held in RAM while it is drawn, or decoded
straight from the network when memory is short.

You also get the backlight as a light in Home Assistant, sensors for WiFi signal,
uptime, free memory and frame draw time, and a restart button.

## Install

`sdpro.yaml` was last built with ESPHome 2026.12.2.

1. Copy [`example.yaml`](example.yaml) to your ESPHome config folder as `sdpro.yaml`.
   In the ESPHome dashboard, create a device and paste it in.
2. Add the values from [`secrets.yaml.example`](secrets.yaml.example) to your
   `secrets.yaml`.
3. Build the firmware with `esphome compile sdpro.yaml`, or **Install** in the
   dashboard.
4. Flash the resulting `firmware.bin`. Check first that your clock has the same
   hardware and pins as in `sdpro.yaml`, and that you have a way to restore it:
   flashing replaces the original firmware.

   `sdpro.yaml` sets the flash mode to `dio` because the updaters of the stock
   firmware and SmartClock-OSS refuse ESPHome's default, `dout`.
5. Once the clock runs ESPHome, update it with `esphome run sdpro.yaml`.

Your file gets [the full config](sdpro.yaml) and the component from GitHub. It must
set the substitutions `wifi_ssid`, `wifi_password` and `api_key`; `name` and
`friendly_name` are optional. Other settings you add are merged with the full config.

The compiled `.bin` contains your WiFi password in readable form.
Do not share it.

## Use

1. After starting, the clock shows `WiFi -` until it is connected, then its IP address.
2. Install geekmagic-hacs in Home Assistant and add the clock by that address.
3. Leave animations off: only 240x240 baseline JPEGs are accepted.

After a power cut the clock starts with its last saved brightness, or stays off if it
was off. A change is saved within about a minute. With `ha-brightness.yaml`, it then
takes the brightness from Home Assistant as soon as it connects: set
`brightness_entity` to the display's Brightness entity from geekmagic-hacs, as in
`example.yaml`.

There is no fallback hotspot. Before you change your WiFi name or password, install
an update with the new ones. Otherwise the clock stays offline until the old network
is back or you flash it over its serial pins.

The HTTP API on port 80 has no password, like the API it emulates. Anyone on your
network can change the picture or restart the clock, so do not expose it to the
internet.

## Use the component in your own config

```yaml
external_components:
  - source: github://Manu3l0us/esphome-sdpro@main
    components: [geekmagic_frame]
```

It needs `spi`, `wifi` and a `light` for the backlight; see `sdpro.yaml`.

| Option | Default | |
|---|---|---|
| `cs_pin` | | Chip select pin |
| `dc_pin` | required | Data/command pin |
| `reset_pin` | required | Panel reset pin |
| `light_id` | required | The backlight |
| `port` | `80` | HTTP port |
| `color_order` | `bgr` | `bgr` or `rgb` |
| `invert_colors` | `true` | Color inversion of the panel |
| `gamma` | `1.0` | Above 1 darkens midtones; `sdpro.yaml` uses 1.2 |
| `saturation` | `1.0` | Above 1 makes colors stronger; `sdpro.yaml` uses 1.15 |

## Tests

The tests run the component on a PC and drive it with geekmagic-hacs' own device
code. They need Linux, `gcc`, `g++` with the address and undefined-behavior
sanitizers, and the Python packages `aiohttp` and `pillow`:

```
python tests/test_host.py <path to a geekmagic-hacs checkout>
```

## License

[MIT](LICENSE), except the bundled JPEG decoder
[TJpgDec](http://elm-chan.org/fsw/tjpgd/) by ChaN (`tjpgd.c`, `tjpgd.h` and
`tjpgdcnf.h`), which keeps its own terms, stated in `tjpgd.c`.
