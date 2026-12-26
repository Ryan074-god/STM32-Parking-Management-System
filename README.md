# STM32G431 停车计费系统

8 个车位，两种车型。串口接收车辆出入场记录，按停车时长向上取整计费。计费逻辑与外设控制分开，电脑上也能验证计费规则。

## 在电脑上运行测试

安装 GCC 后，在本目录执行以下命令（Windows PowerShell）。

~~~powershell
gcc -std=c99 -Wall -Wextra parking.c test_parking.c -o test_parking.exe
./test_parking.exe
~~~

测试通过时预期输出 `ALL_TESTS_PASSED=91`。这个数字是检查计数，包含消息返回值检查。用例覆盖闰年、格式错误、费率调整、满位拒绝与车位释放。

## 串口示例

以 9600 波特率、8N1 发送下列两条消息。

| 操作 | 发送内容 | 预期响应 |
|---|---|---|
| 入场 | `VNBR:D583:200202120000` | 无回复 |
| 出场 | `VNBR:D583:200202213205` | `VNBR:D583:10:20.00` |

停车 9 小时 32 分 5 秒，按 10 小时计费，每小时 2 元。

## 移植到开发板

- [parking.c](parking.c) 处理报文、日期、车位状态和费用。[test_parking.c](test_parking.c) 只用于电脑测试，须从固件构建中排除。
- [app.c](app.c) 处理 UART、按键消抖、LCD、LED 和 PWM。[main.c](main.c) 提供时钟与主循环入口。
- 硬件部分为应用源码。需在 STM32G431RBTx 工程中配置 STM32G4 HAL、CMSIS、启动文件和板级 LCD 接口（lcd.h）。使用本目录对应文件替换同名入口和中断实现，避免重复定义。未附课程驱动及完整 Keil 工程。

主机测试不覆盖硬件时序、接线或显示效果。
