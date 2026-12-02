#pragma once
/* One-time init shared by the hardware tests (GPIO 4 must be unconnected). */
void test_line_init(void);     /* sr_line_init({4, false, true}) once */
void test_drain_frames(void);  /* discard queued RX frames */
void test_line_reinit_default(void); /* deinit, then sr_line_init({4, false, true}) again */
