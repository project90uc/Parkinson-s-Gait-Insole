# Project90: ESP-IDF two-sensor bench test

This is a proposed conversion of `blink/Test_Code/sensor_voltage_difference.ino`.
It is a **separate ESP-IDF project** alongside `blink/`. Opening/building the old
`blink/` project will still run the original LED example.

## Hardware and software assumptions

- ESP32-C6 board using an ESP32-C6-WROOM-1 module, inferred from the uploaded
  Arduino sketch and existing VS Code/lockfile configuration. Physically confirm
  the board before flashing. This is not an original ESP32 or ESP32-S3 pin map.
- ESP-IDF **6.0.x**, matching the existing repository's 6.0.0 lockfile/setup.
- Sensor 1 divider output: **GPIO2 = ADC1 channel 2**.
- Sensor 2 divider output: **GPIO3 = ADC1 channel 3**.
- Each divider: 3.3 V -> FSR -> measured junction -> fixed resistor -> ground.
  The ADC pin connects to that junction. Use a common ground and confirmed
  resistor values. Do not connect a 5 V signal or bare sensor without its divider.
- ADC attenuation: `ADC_ATTEN_DB_12`; 12-bit reads; separate C6 curve-fitting
  calibration handle for each channel. This calibrates voltage, NOT force/pressure.
- Default sampling interval: **20 ms = target 50 paired readings/s**.
- Default ADC averaging: **8 interleaved reads per sensor per pair**.
- Console output: **one summary per second**. Statistics include every successful
  acquired pair, not just the pair shown in the latest summary.

Sampling and console output run in different FreeRTOS tasks. ADC reads are
sequential, not simultaneous. Interleaving reduces the separation of the two
sensor averaging windows; it does not make the channels simultaneous.

## Build and run (Windows / VS Code)

1. Install Espressif's ESP-IDF extension and the framework/tools using the
   ESP-IDF Installation Manager. Choose the team's agreed ESP-IDF 6.0.x version.
2. Copy `sensor_comparison/` into the team repository beside `blink/`.
3. In VS Code, open **the `sensor_comparison` folder** with File -> Open Folder.
4. Run `ESP-IDF: Select Current ESP-IDF Version` and select 6.0.x.
5. Run `ESP-IDF: Open ESP-IDF Terminal`. In that terminal:

   ```sh
   idf.py set-target esp32c6
   idf.py build
   ```

6. Connect the confirmed C6 board with a data-capable USB cable. Select the COM
   port that appears for your own board. Replace COM6 in this example:

   ```sh
   idf.py -p COM6 flash monitor
   ```

7. The monitor baud rate defaults to 115200. Exit with **Ctrl+]**.

The VS Code build/flash/monitor commands are equivalent if the correct project,
target, ESP-IDF setup and port are selected. No board is needed to compile.

## Console port choice

Some C6 boards have a USB-to-UART connector and a separate native USB connector.
Uploading successfully through a connector does not guarantee console output is
configured for that same connector. If there is no output, run:

```sh
idf.py menuconfig
```

Under **Component config -> ESP System Settings**, choose the **Channel for console
output** appropriate to the connector used: default UART for the USB-to-UART
bridge, or USB Serial/JTAG for the native USB serial console. Rebuild and reflash.
Names may differ slightly with the installed patch release. Do not copy another
developer's COM port or FTDI/OpenOCD configuration without matching hardware.

## Adjust test timing

Run `idf.py menuconfig` -> **Project90 sensor comparison**.

- 20 ms interval = 50 Hz starting configuration.
- 10 ms interval = 100 Hz, only after verifying acquisition time and overruns.
- The original Arduino sketch used 32 ADC samples per sensor; the new default
  is 8. Change it if needed, and record it with the trial results.
- `CONFIG_FREERTOS_HZ=1000` in sdkconfig.defaults supports integer-millisecond
  timing. Do not change the RTOS tick rate without revisiting sampling periods.

These rates are engineering test settings, not validated clinical requirements.

## Reading the output

- `trial`: increments after a reset request.
- `t_us`: midpoint of the entire acquisition block, microseconds since ESP timer
  initialization. This is not wall-clock time or a timestamp for simultaneous ADCs.
- `duration_s`: elapsed time since this trial started/reset.
- `n`: valid averaged pairs included in the statistics.
- `attempts`: attempted pairs; rejected reads do not enter the statistics.
- `V1`, `V2`, `diff`: latest voltages and V1 minus V2, in volts.
- `mean_V1`, `mean_V2`: running means since the last reset.
- `mean_diff`: mean of signed V1 minus V2. Positive/negative differences can cancel.
- `mean_abs_diff`: mean of the absolute differences, avoiding that cancellation.
- `V1_min/max`, `V2_min/max`, `diff_min/max`: extrema of averaged valid pairs
  since the last reset, not extrema of every individual ADC conversion.
- `raw1`, `raw2`: latest averaged uncalibrated ADC counts, useful to spot clipping.
- `dt_us`: interval between the latest two valid acquisition blocks.
- `max_dt_us`: maximum such interval since reset (including gaps from failed reads).
- `acquire_us`: time spent taking/calibrating one averaged pair.
- `errors`: pairs rejected because a read or calibration conversion failed.
- `overruns`: sampling iterations that did not finish before the next scheduled
  wakeup. A delayed iteration resets scheduling instead of issuing catch-up bursts.

Type **r** in the monitor to reset means, extrema and timing counters and start
a new trial. Use **R** as an alternative. If the selected console does not accept
input, press the board's RESET button; a reboot restarts the trial number at 1.

## Suggested bench verification

1. Confirm the 3.3 V divider wiring and board model; inspect both unloaded voltages.
2. Run for 10 seconds. At 50 Hz, valid sample count should increase by roughly 500.
   Verify actual dt is near 20,000 us and errors/overruns remain zero or investigate.
3. Press sensor 1 alone, then sensor 2 alone. Confirm direction/sign changes.
4. Apply the same repeatable load separately to each sensor and compare response.
   Swap sensor inputs to distinguish sensor differences from channel/wiring effects.
5. Reset before each equal-duration trial: unloaded, standing, normal walking,
   deliberate shuffling. Record sensor placement, shoe, load, timing and averaging.
6. Inspect signed AND absolute means alongside timing/variation. A mean alone is
   not evidence of shuffling, freezing of gait, or a clinical threshold.

This program does **not** save full-rate waveforms: a length-one queue deliberately
keeps only the latest preview snapshot. Do not use the once-per-second terminal
output to reconstruct gait timing. Add a separate loss-checked acquisition queue
and CSV/SD recording before time-series analysis. SD, BLE and vibration are not
implemented in this conversion.

## Validation status

The standalone statistics code was compiled with GCC and checked against signed
cancellation, absolute means, extrema, reset, constant input and varying input.
The ESP-IDF toolchain and a physical C6 board were not available in the review
environment. **An ESP-IDF build, flash and hardware timing/calibration test are
still required.** This is proposed prototype code, not hardware-validated firmware.

Host statistics test (Linux/macOS with GCC):

```sh
gcc -std=c11 -Wall -Wextra -Werror -pedantic -I main main/comparison_stats.c tests/test_comparison_stats.c -lm -o /tmp/project90_stats_test
/tmp/project90_stats_test
```

## Official references

- Installation: https://docs.espressif.com/projects/vscode-esp-idf-extension/en/latest/installation.html
- ESP32-C6 ADC oneshot: https://docs.espressif.com/projects/esp-idf/en/v6.0/esp32c6/api-reference/peripherals/adc/adc_oneshot.html
- ESP32-C6 ADC calibration: https://docs.espressif.com/projects/esp-idf/en/v6.0/esp32c6/api-reference/peripherals/adc/adc_calibration.html
- ESP32-C6 ADC pin mapping: https://docs.espressif.com/projects/esp-idf/en/v6.0/esp32c6/api-reference/peripherals/adc/index.html
