<p align="center"><img src="docs/logo/banner.png" alt="Myna 八哥"></p>

# Myna 八哥

[English](README.en.md) · [截图](#截图) · [安装](#安装) · [按键](#按键) · [常见问题](#常见问题) · [支持这个项目](#支持这个项目)

**让模拟对讲机说数字话。** Myna 是 BT-9000（硬件即 Radtel RT-950 Pro）的替换固件，加上一个在浏览器里运行的写频软件。
八哥是会学说话的鸟，这台机器出厂时只会模拟，现在学会了七种数字语音。

声码器和协议栈来自同一作者的 [OpenDMR](https://github.com/va3bpf/OpenDMR)。

## 功能

- **语音，收和发**：NFM、FM、DMR、P25、YSF、NXDN48、NXDN96、D-STAR、M17、AM、USB、LSB
- **同屏三个信道**：A 是主信道，B 有自己的 PTT，C 备用，一个键轮换
- **来电显示**：呼号、名字和国家，取自装在电台里的 ID 库
- **收音机**：调频（带台名和节目文字）、长波、中波、短波；短波等波段的 LSB/USB 要另装 SI4732 的 SSB 补丁（不随本软件提供：下载 [patch_init.h](https://github.com/pu2clr/SI4735/blob/master/src/patch_init.h)，点 **Download raw file**，再在写频软件的“收音机电台”页打开它）
- **APRS**：听到的台站、距离和方向；按 PTT 或定时发自己的位置（定时默认关）
- **业余卫星**：17 颗的过境时间、天空轨迹、多普勒自动修正
- **GPS、时钟、频谱、扫描、亚音、区域、联系人**
- **写频软件**：用 Chrome 或 Edge 打开就能用，刷机、改信道、装语言都在里面
- **中文和英文界面**，[其他语言欢迎翻译](languages/README.md)

## 截图

<p align="center">
  <img src="docs/images/zh/channel.png" width="23%" alt="信道">
  <img src="docs/images/zh/vfo.png" width="23%" alt="VFO">
  <img src="docs/images/zh/call.png" width="23%" alt="收到呼叫">
  <img src="docs/images/zh/transmit.png" width="23%" alt="正在发射">
</p>
<p align="center">
  <img src="docs/images/zh/menu.png" width="23%" alt="菜单">
  <img src="docs/images/zh/scope.png" width="23%" alt="频谱">
  <img src="docs/images/zh/gps.png" width="23%" alt="GPS">
  <img src="docs/images/zh/radio.png" width="23%" alt="收音机">
</p>
<p align="center">
  <img src="docs/images/zh/aprs.png" width="23%" alt="APRS台站列表">
  <img src="docs/images/zh/aprs-station.png" width="23%" alt="APRS台站详情">
  <img src="docs/images/zh/satellites.png" width="23%" alt="卫星过境">
  <img src="docs/images/zh/satellite.png" width="23%" alt="卫星跟踪">
</p>

写频软件：

<p align="center"><img src="docs/images/zh/cps.png" width="94%" alt="写频软件"></p>

<sub>电台画面由固件自己的画图代码在电脑上画出，内容都是示例。</sub>

## 安装

**需要**：写频线（装好驱动）、Chrome 或 Edge 浏览器、电量充足的电台。不用装别的软件。

1. **下载**：从 [Releases](../../releases) 下载最新的 `Myna-….zip`，整个解压。
2. **打开写频软件**：接好写频线，用 Chrome 或 Edge 打开里面的 `cps/index.html`。
3. **刷固件**：左边选“刷固件”，打开 `firmware` 文件夹里的 `.btf` 文件，点“刷入”，选写频线的串口。第一次刷时，按提示把电台关机再开机，约 1 分钟；以后升级约 10 秒。
4. **装中文**：点“连接”，在“语言和字库”里勾上中文，点“写入语言和字库”，再在电台的 Display 菜单里选中文。
5. **填自己的资料**：在“本台”里填呼号和 DMR ID，加上自己的信道，点“写入电台”。

更详细的步骤见[安装说明](docs/install.md)，压缩包里也有一份。

> ⚠️ **刷机前请先看**
>
> - 这是实验固件，风险自负。发射要有执照，并遵守当地的规定。
> - **原厂的信道和设置会丢。** 以后可能退回原厂的话，先用别的工具备份整片 SPI Flash。
> - 本机校准和原厂引导程序不会被改写。刷到一半断开，关机再开重新刷就行。

## 目前的限制

- 发射功率约 50 mW，只在 144–148 和 430–450 MHz 能发射；2 米的发射还没有实测过
- DMR 可以接收中继，但还不能经中继发射
- 数字模式只在测试台上测过，还没有和别的品牌电台通过话
- APRS 和卫星还没有在真实环境里试过
- 还没有：三个信道轮流守候、DCS、蓝牙音频

欢迎试用后在 [Issues](../../issues) 里告诉我们结果。

## 写频软件

信道、区域、联系人、本台、APRS 和收音机电台都在这里编辑，点“写入电台”就生效。还可以：

- 导入导出 CSV，也能读 CHIRP、OpenGD77 和 OpenDMR 的
- 装 ID 数据库，来电时显示呼号、名字和国家
- 装语言和字库，更新卫星轨道
- 刷固件，备份和恢复整片存储

## 按键

| 键 | 主屏 |
|---|---|
| 数字 | VFO：直接输频率，`1455` + OK 是 145.500。信道不能改频率，先按 V/M 回到 VFO |
| 上、下 | VFO：选“收”或“发”；信道：换信道 |
| 旋钮 | 走一个步进；信道：换信道 |
| OK | 系统菜单；按住 0.6 秒编辑信道 |
| 左 / 右 | 最近听到 / 频谱 |
| A/B/C | 三个信道轮换：B 到 A，C 到 B，A 到 C |
| V/M | 频率 ↔ 信道 |
| `*` 或侧键 1 | 监听 |
| `#` | 静音 |
| 侧键 2 | 扫描，任意键停 |
| PTT A、外接 PTT / PTT B | 用 A / B 发射；C 不发射 |

菜单 → 工具：

| 页 | 按键（返回键退出） |
|---|---|
| 收音机 | 旋钮调谐，左右搜台，上下换已存的台，V/M 换波段（按住往回），侧键 1 切换 AM/LSB/USB，侧键 2 扫描，OK 换下面的内容，按住 OK 改步进、带宽等，数字输频率，`*` 存台或删台 |
| APRS | 上下选台站，OK 看详情，左右换频率，V/M 设定时发送，`*` 听声音，PTT 发一次位置 |
| 卫星 | 上下选，OK 打开；打开后左右换频率对，PTT 发上行，PTT B 发激活用的亚音 |

## 常见问题

- **点“连接”没有回应**：看电台开机没有，写频线有没有插到底，别的写频软件关了没有。电台里还是原厂固件时连不上，直接去“刷固件”。
- **找不到串口**：先装写频线的驱动；浏览器要用 Chrome 或 Edge，Firefox 和 Safari 不支持。
- **刷机中断，电台开不了机**：没有坏。接好线，在“刷固件”里再刷一次，按提示关机再开机。
- **APRS 和卫星显示“位置未知”**：到室外等 GPS 定位，或在“本机”里填自己的网格。
- **卫星时间不准**：轨道数据会过时，一两周在写频软件的“卫星”页更新一次。
- **关机后时间没了**：这台电台没有时钟电池，GPS 收到信号后会自动对时。

## 支持这个项目

Myna 是业余时间做的免费项目，开发和测试要花不少时间和 AI 工具的费用。如果它对你有用，欢迎捐赠，支持后续的维护和新功能。
它和 OpenDMR 是同一个作者，捐赠入口也是同一个，所以页面上写的是 OpenDMR。

<a href="https://ko-fi.com/opendmr"><img src="https://ko-fi.com/img/githubbutton_sm.svg" alt="在 Ko-fi 上支持"></a>

- **微信赞赏**：扫下面的赞赏码
- **Ko-fi**（信用卡等）：<https://ko-fi.com/opendmr>
- **PayPal**（可用余额，不需要信用卡）：<https://paypal.me/va3bpf>

<p align="center"><img src="docs/donate/wechat.jpg" width="240" alt="微信赞赏码"></p>

## 参与

翻译成其他语言不用会编程，见[翻译说明](languages/README.md)。

## 许可

可以看、改、再发布，保留声明；**商用要作者书面同意**，见 [LICENSE](LICENSE)。别人的部分各按原来的许可，见 [NOTICE](NOTICE) 和 `licenses/`。
AMBE+2 和 IMBE 是 DVSI 的专利技术，这里不授予任何专利许可。

## 致谢

引脚和引导程序协议的资料来自 [Ferrite](https://github.com/FerriteFW/ferrite)（PolyForm Noncommercial）的公开文档和源码，这里的代码是重新写的。
声码器的参数解码和码表来自 mbelib，P25 的帧内位置来自 DSD。
