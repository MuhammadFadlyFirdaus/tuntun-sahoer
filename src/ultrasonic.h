#pragma once
// HC-SR04 on TRIG GPIO2 / ECHO GPIO12 and the ultrasonic hazard task (core 0).

// Sets up pins and starts the ultrasonic task.
void ultrasonicBegin();

// One measurement in metres, or -1 when there is no echo within ECHO_TIMEOUT_US.
float ultrasonicReadM();
