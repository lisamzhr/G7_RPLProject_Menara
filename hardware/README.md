# Hardware & ESP32 Firmware

Full hardware and firmware documentation has been consolidated under [`docs/hardware/`](../docs/hardware/):

- **[ESP32 Firmware & Hardware Guide](../docs/hardware/firmware-guide.md)** — Bill of materials (BOM), pin map, capacitive soil calibration, safety mechanisms, mock firmware, and Wi-Fi Captive Portal onboarding.
- **[Hardware Circuit Diagram](../docs/hardware/circuit.md)** — System schematic, power stage, and GPIO wiring.

## Quick Commands

```bash
cd hardware/firmware
cp include/secrets.example.h include/secrets.h
# Edit include/secrets.h with your API_BASE_URL (and optional Wi-Fi credentials)
pio run -e menara        # Build physical hardware firmware
pio run -e menara_mock   # Build mock environment firmware
pio test -e native       # Run native unit tests
```
