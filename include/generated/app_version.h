#ifndef _APP_VERSION_H_
#define _APP_VERSION_H_

#define APP_VERSION              1259     //(VERSION_MAJOR<<24)|(VERSION_BOARD_TYPE<<16)|(VERSION_HW<<8)|(VERSION_MINOR+1)
#define APP_VERSION_MAJOR        0
#define APP_VERSION_BOARD_TYPE   0   //0:bms_stm32f1 1:pms_stm32g4 2:router_canfd_stm32g4
#define APP_VERSION_HW           4
#define APP_VERSION_MINOR        235
#define APP_DATA                 20240328
#define APP_BUILD_TIMESTAMP      1711609371

#define APP_VERSION_STRING       "20240328-0.0.4.235-tita_bms"

#endif /* _APP_VERSION_H_ */
