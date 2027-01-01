## Wiring

| Connection | ESP32-C3 GPIO |
| --- | ---: |
| Battery voltage sense (two equal 480 kOhm resistors) | 0 |
| MPU6050 SDA | 6 |
| MPU6050 SCL | 7 |
| M1 front-left PWM | 1 |
| M2 front-right PWM | 10 |
| M3 rear-right PWM | 4 |
| M4 rear-left PWM | 3 |

Use motor drivers that accept 3.3 V logic and share ground with the ESP32.
The motor outputs are PWM speed commands; the drivers and motors must match
the configured motor/propeller rotation directions. Check the board pinout
and wiring before powering it.

The MPU6050 is mounted chip-side down, with its +Y axis toward the drone's
front and +X toward its left. `drone.ino` maps those sensor axes into body
axes X-forward, Y-left, Z-up. If the board is remounted, update that mapping;
level calibration alone cannot detect which direction is the drone's front.

## Hover controller

The web page has one vertical throttle slider. Roll and pitch are automatically
kept level; yaw rate is held near zero. The MPU6050 alone cannot hold altitude
or a GPS position, so throttle must be adjusted manually and wind can move the
drone.

Both the motor tester and flight code use 8-bit PWM (0-255). A bench value of
205 is about 80% of the slider range, but actual hover throttle varies with
the battery, propellers, and airframe. `ANGLE_P`, `kp`, `ki`, and `kd` in
`drone.ino` control self-leveling. Open PID on the web page to adjust P, I,
and D while disarmed; changes apply immediately and Save PID stores them across
restarts. The page disables tuning while armed. Adjust one gain at a time and
check sensor readings and motor corrections with propellers removed before
flight.kk