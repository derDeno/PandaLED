<div align="center">
  <img width="150" alt="PandaLED" src="https://derdeno.github.io/PandaLED/img/logo.png" />
</div>

# PandaLED

PandaLED is an ESP32 lighting controller for Bambu Lab P1 and X1 printers.

[![Documentation](https://img.shields.io/badge/docs-PandaLED-blueviolet?style=for-the-badge)](https://derdeno.github.io/PandaLED/)
[![License](https://img.shields.io/badge/license-Noncommercial-blue?style=for-the-badge)](LICENSE)
[![GitHub issues](https://img.shields.io/github/issues/derDeno/PandaLED?style=for-the-badge)](https://github.com/derDeno/PandaLED/issues)

## Firmware status

The firmware is being rewritten. There is no build, release or web installer for
the new firmware yet. The [guides and API reference](https://derdeno.github.io/PandaLED/)
describe the previous firmware.

## Hardware revision 1.6

- ESP32-WROOM-32E-N8R2 module
- Three-pin output for 5 V addressable LED strips such as the WS2812B
- Six-pin output for analog RGB+CCT LED strips
- GPIO headers, USB-C and a DC barrel jack

See [assembly and power](https://derdeno.github.io/PandaLED/getting-started/assembly/)
and [connectors and GPIO](https://derdeno.github.io/PandaLED/getting-started/what-can-i-connect/).

## Development

PandaBoards publishes firmware changes to `dev`. Only pull requests from this
repository's `dev` branch go into `main`. The `gh-pages` branch contains the
generated documentation. Please use [issues](https://github.com/derDeno/PandaLED/issues)
for bug reports and feature requests.
