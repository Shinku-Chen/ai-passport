#pragma once

#include "bsp_button.h"

void yahbs_app_run(void);
// 平台按键回调（main.c 保留 key_guard 顺序）转发到有界输入队列。
void yahbs_app_key(bsp_btn_t btn, bsp_btn_ev_t ev);
bsp_btn_cb_t yahbs_platform_key_cb(void);
void yahbs_platform_set_ready(void);
