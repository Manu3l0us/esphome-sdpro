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

1. Clone this repository and create your secrets file:

   ```
   git clone https://github.com/Manu3l0us/esphome-sdpro.git
   cd esphome-sdpro
   cp secrets.yaml.example secrets.yaml
   ```

2. Fill in `secrets.yaml`.
3. Build the firmware with `esphome compile sdpro.yaml`.
4. Flash the resulting `firmware.bin`. Check first that your clock has the same
   hardware and pins as in `sdpro.yaml`, and that you have a way to restore it:
   flashing replaces the original firmware.

   `sdpro.yaml` sets the flash mode to `dio` because the updaters of the stock
   firmware and SmartClock-OSS refuse ESPHome's default, `dout`.
5. Once the clock runs ESPHome, update it with `esphome run sdpro.yaml`.

`sdpro.yaml` gets the component from this repository on GitHub, so that file and
`secrets.yaml` are all you need. To build your own changes to the component, set
`source` in `sdpro.yaml` to `{type: local, path: components}`.

The compiled `.bin` contains your WiFi and hotspot passwords in readable form.
Do not share it.

## Use

1. After starting, the clock shows `WiFi -` until it is connected, then its IP address.
2. Install geekmagic-hacs in Home Assistant and add the clock by that address.
3. Leave animations off: only 240x240 baseline JPEGs are accepted.

If the clock cannot reach your network, it opens a hotspot named
`sdpro-test-fallback`, after `name` in `sdpro.yaml`.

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
