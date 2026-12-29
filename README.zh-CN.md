# CarWith to Tesla

[English](README.md) · [简体中文](README.zh-CN.md)

**在 Intel Atom 特斯拉车机上原生使用小米 CarWith（ICCOA CarLink）投屏——支持有线 USB 与 5 GHz 无线，直接显示在车机自己的屏幕上。**

<p>
  <img alt="平台：Tesla Intel Atom / MCU2" src="https://img.shields.io/badge/%E5%B9%B3%E5%8F%B0-Tesla%20Intel%20Atom%20(MCU2)-d97706">
  <img alt="实测车机版本：2026.2.11" src="https://img.shields.io/badge/%E5%AE%9E%E6%B5%8B%E8%BD%A6%E6%9C%BA%E7%89%88%E6%9C%AC-2026.2.11-2563eb">
  <img alt="参考车型：2021 款 Model 3" src="https://img.shields.io/badge/%E5%8F%82%E8%80%83%E8%BD%A6%E5%9E%8B-2021%20Model%203-b91c1c">
  <img alt="许可证：GPL-3.0" src="https://img.shields.io/badge/%E8%AE%B8%E5%8F%AF%E8%AF%81-GPL--3.0-16a34a">
  <img alt="不提供 root 方法" src="https://img.shields.io/badge/root%20%E6%96%B9%E6%B3%95-%E4%B8%8D%E6%8F%90%E4%BE%9B-475569">
</p>

> [!IMPORTANT]
> **已验证的参考环境：2021 款特斯拉 Model 3，Intel Atom（MCU2）车机，车机版本 2026.2.11。**
> 其他年款、车型、硬件版本、车机固件、手机或地区均**未验证，请自行测试并自负风险**。本项目的偏移量/ABI 不适用于 AMD Ryzen（MCU3）车机。
>
> **关于 root：** 本项目需要你自己的车辆已经具备合法授权的 root/SSH 环境。这里**不提供任何 root 方法**——没有漏洞利用、没有提权教程、没有密钥、没有开启 root 服务的步骤。
>
> **项目状态：** 实验性的逆向研究快照（`v0.1.0`）。动手前请先阅读[兼容性与限制](#兼容性与限制)。

CarWith to Tesla 是一个**车机端接收器**，对接小米 CarWith 使用的 ICCOA CarLink 投屏协议。它直接运行在 Intel Atom 车机上：手机通过 USB 或车机发出的 5 GHz Wi-Fi 热点接入，车机用 Intel VAAPI 硬解手机传过来的 H.264 画面，用 ALSA 播放 AAC 音频，并把车机触摸回传给手机。界面通过 QtCar 插件接入特斯拉原生环境，应用栏会出现 `CarWith` 与 `CW Settings` 两个入口。

本仓库只包含**车机端实现**，不需要也不要把它当成额外的投屏盒、外接屏、电脑依赖或手机端补丁。

---

## 界面预览

> **预览说明：** 以下图片由当前界面的绘制源码 [`src/stage4/carwith_view4.c`](src/stage4/carwith_view4.c) 离线渲染，用于文档展示，**不是实车拍照**。真实颜色、尺寸、语言与显示状态取决于车机固件和实时连接情况；图中的设备名使用的是通用占位名。

<table>
  <tr>
    <td width="50%" align="center"><img src="docs/images/preview-home-dark.png" alt="CarWith 主页：等待连接（夜间模式）"></td>
    <td width="50%" align="center"><img src="docs/images/preview-settings-dark.png" alt="CW Settings：无线连接（夜间模式）"></td>
  </tr>
  <tr>
    <td align="center"><sub>主页：等待有线 USB 或 5 GHz 无线 CarWith 连接</sub></td>
    <td align="center"><sub>连接设置：BLE 广播、5 GHz SoftAP、一键修复、已配对设备</sub></td>
  </tr>
  <tr>
    <td width="50%" align="center"><img src="docs/images/preview-settings-advanced.png" alt="CW Settings：高级功能（日间模式）"></td>
    <td width="50%" align="center"><img src="docs/images/preview-settings-keypad.png" alt="修改热点密码的屏幕数字键盘"></td>
  </tr>
  <tr>
    <td align="center"><sub>高级功能、可选车机开关与一键撤销</sub></td>
    <td align="center"><sub>修改热点密码的屏幕数字键盘</sub></td>
  </tr>
</table>

更多预览：[主页 · 日间模式](docs/images/preview-home-light.png)。当前界面文案为中文（和实测车机语言一致）。

---

## 功能说明

### 1. 有线 USB 投屏
- 车机端通过 `libusb` 走 USB AOA 接收 **ICCOA CarLink** 会话。
- 针对车机 USB 主机控制器的连接限流有冷却保护，并在主页提供**重新探测 USB 手机**按钮。
- 在无线待机时检测到手机插入 USB，也会自动切换到有线连接。

### 2. 5 GHz 无线投屏
- 车机通过 **BLE UnionShare / CarWith 广播**（`BSA · 0xFCFB`）发布热点信息，手机可发现车机。
- 内置 **5 GHz SoftAP**：网卡 `cw0`，SSID `TeslaCW-5G`，信道 149（5745 MHz），并带内置 DHCPv4 服务。
- 可选的**车载流量共享**：只为独立的 `CARWITH_AP` / `CARWITH_FWD` / `CARWITH_NAT` 链添加规则，并明确阻断通往车辆内网 `192.168.90.0/24` 的转发。
- 多重看门狗：热点掉线自动重建、蓝牙广播异常自动重置、无线对端静默 6 秒后重建会话并恢复广播。
- 设置页提供**一键修复**、**配对新手机**、**取消配对**；支持自动回连。
- 界面提示的首次配对 PIN 为 `123456`。
- 开源版本的热点默认密码为 **`246813579`**（公开占位值）。**启用热点前请到 `CW Settings` 改成你自己的强密码**；原作者的个人热点密码没有包含在仓库中。

### 3. 视频管线
- 手机通过 RTP / MPEG-TS 发送 H.264；车机用 FFmpeg 调用 **Intel VAAPI**（`iHD`）硬解，VAAPI 不可用时保留软件回退路径。
- 解码帧写入原生 X11 Pixmap，再用 XRender 按当前窗口几何合成。
- 分屏与全屏采用保持原始宽高比的适配，不拉伸；分屏模式还处理了 Xiaomi CarWith 的四角黑色三角，实现圆角遮罩。
- 画布优先级可在设置页切换，切换后自动重连生效。

### 4. 音频
- **AAC** 音频由 FAAD2 解码，以 48 kHz 双声道输出到 ALSA。
- 两条输出通道：`app_out_chromium`（默认）或 `app_out_media`，可在 `CW Settings` 切换，重连后生效。
- 设置页可调 10%–100% 的导航/媒体音量。

### 5. 触控、手势与特斯拉原生体验
- 车机屏幕的多点触摸会映射回手机虚拟显示画布，经 CarLink 的 UIBC/触摸通道回传给手机。
- **实时边缘滑动：** 分屏时从左缘向内拖可跟随手指实时展开全屏；全屏时从内侧边缘反向拖回可分屏，窗口边缘以 1:1 跟手。
- 支持特斯拉原生风格的**顶部下拉收起**。
- 应用栏中的 `CarWith` 与 `CW Settings` 由 QtCar 插件接入，不替换原厂文件。
- **倒车与驾驶辅助让出画面：** 倒车影像、泊车辅助、盲区摄像头、驾驶员告警出现时让出屏幕，结束后恢复；可设置自动恢复开关与恢复延时（立即或若干秒）。
- **方向盘媒体键：** 左轮的上一曲/下一曲/播放暂停会转交给 CarWith；电话、巡航、语音按键保持原厂用途；插件停用/卸载时恢复原厂信号连接。
- 跟随特斯拉日间/夜间模式；可设置连接成功后自动打开、记住上次分屏/全屏布局。

### 6. 更新与重启后可保留的设置
`CW Settings` 的设置保存在 `settings.conf` 中：

| 设置项 | 行为 |
| --- | --- |
| CarWith 蓝牙 / Wi-Fi 热点 | 开关 BLE 广播与 5 GHz SoftAP |
| 热点密码 | 用屏幕数字键盘修改 5 GHz 热点密码（至少 8 位） |
| 一键修复 / 配对新手机 / 取消配对 | 重置 BLE 与热点；取消配对时清空配对缓存 |
| 画面显示模式 | 全屏优先（1920×1100）或分屏优先（1180×1020）画布 |
| 导航 / 媒体音量 | 10%–100% |
| 热点共享车载流量 | 使用独立 NAT 链，阻断车辆内网网段 |
| 连接成功自动打开 CarWith | 除倒车等安全状态外自动弹出窗口 |
| 记住上次分屏 / 全屏布局 | 持久化布局选择 |
| 退出 R 挡自动恢复窗口 / 倒车恢复延时 | 自动恢复开关与延时 |
| 音频输出通道 | `app_out_chromium` / `app_out_media` |

### 7. 安全安装与回滚
- `carwith-rootd` 是一个小型托管进程：从 `/tmp` 启动界面与链路守护进程，记录所有 PID、bind mount、防火墙链、临时文件；卸载时恢复原厂 AppArmor 配置；QtCar 连续异常会触发**两次失败的熔断器**，不会无限重启导致车机界面崩溃。
- **Fail-closed 兼容性校验：** QtCar 插件校验 QtCar / libQtCarGUI / libQtCarUIFramework 的精确 GNU Build ID 以及视图 ABI 大小（仅针对已验证固件）；不匹配时拒绝加载，绝不猜测偏移量。
- 运行时文件位于 `/tmp/carwith-0.1.0`，持久化设置与安装包位于 `/opt/games/var/carwith`。代码不写入只读根文件系统，也不关闭 dm-verity。
- **Windows 图形化安装/卸载工具**（`TeslaCarWith-Manager.exe`，源码在 `src/manager_win`）：
  - 内置车机运行包与部署/卸载脚本；
  - 通过你**已有的合法 SSH 访问**上传（Windows 自带 OpenSSH 的 `ssh.exe` / `scp.exe -O`）；
  - 任何写入前要求确认车辆处于 P 挡、静止且屏幕已唤醒；
  - 在车机上校验安装包 SHA-256 后才执行；
  - 支持**检查连接与状态**、**一键安装/更新**、**仅停止运行**（保留持久化文件）、**彻底卸载恢复原厂**（删除持久化文件）。

> 管理器只是包装了需要 root 权限的部署脚本，使用它并不会获取 root。本仓库不提供获取 root、开启 SSH 或设置常驻 root 入口的方法。

### 8. 可选、可撤销的车机增强功能（实车 2026.2.11 已验证）

`CW Settings` 已重构为特斯拉原生风格的 5 分栏界面（`无线与热点`、`画面与音频`、`全屏与哨兵`、`车机增强`、`系统与维护`），支持日间/夜间模式自适应，所有增强开关**默认关闭、零只读根分区写入、随时可一键撤销**：

| 功能开关 | 在已验证的 2026.2.11 Atom 基线中的作用 | 如何撤销 |
| --- | --- | --- |
| **Atom 车机原生全屏 UI（免重启）** | 纯内存解锁左侧车模可视化栏全屏拖动展开（不改动原厂 3D 车模、不写任何系统文件、免重启 `QtCar`），挂挡行驶自动收起 | 关闭开关即刻还原原厂字节 |
| **哨兵模式远程查看摄像头（CN 解锁）** | 仅在 P 挡可切换；以精确 MD5 校验（fail-closed）并通过纯 `/tmp` bind mount 启用 `QtCarServer` + `hermes-livestream` + `libQtCarGUI` 远程摄像头能力；手机国区客户端需自行配合 LSPosed 模块使用 | 关闭开关、停止或卸载即卸载挂载并恢复原厂 |
| **软重启中控界面 (`QtCar`)** | P 挡二次点击确认联锁；仅重启中控 UI（约 10 秒），`carwith-rootd` 自动等待新 `QtCar` 并重新注入 CarWith 与高级设置图标 | 无需撤销（不影响热点与持久化配置） |
| **动态 `phy#N` 热点自愈** | 修复关闭再打开车机 Wi-Fi 后 `bcmdhd` 重载导致 `cw0` 卡在异常状态的问题，重新开启 Wi-Fi 后 3 秒内自动重建 `TeslaCW-5G` 并重绑 DHCP | 关闭热点开关或卸载即停用 |
| **行驶中观看剧场** | 写入已有的 QtCar 乘员播放数据值：`FEATURE_disablePassengerPlay=false`、`FEATURE_ignorePassengerPlaySeatSensor=true`、`GUI_arcadePassengerPlayAllowed=true`、`GUI_theaterIsLimitedToAudioOnly=false`、`GUI_browserIsLimitedToAudioOnly=false` | 关闭开关：逐项恢复开启前捕获的原值 |
| **行驶中个性喇叭** | 保持 `GUI_pesHornSoundEnabled` 开启，让已选的 Boombox 个性喇叭音效可在行车挡位播放；**不修改 `GUI_disableHorn`，不会屏蔽原车喇叭**。请先在 P 挡选好音效 | 关闭开关即恢复原值；插件卸载/退出时也自动恢复 |
| **座椅调节功能** | 写入 `FEATURE_enableSeatAdjustment=true`，开放 QtCar 的屏幕座椅调节入口 | 关闭开关：恢复开启前捕获的原值 |
| **屏蔽 OTA 更新** | 抑制原厂更新弹窗（`GUI_suppressSoftwareUpdatePopup`），并通过私有 `/etc/hosts` bind mount 将 `va.tesla.cn` 指向黑洞地址 | 关闭开关、停止 CarWith 或卸载：恢复原值，并卸载/删除 hosts 覆盖层 |
| **一键撤销全部车机增强** | 点一下 `车机增强` 底部的按钮 | 关闭全部增强开关（含全屏 UI 与哨兵远程），恢复所有原厂值并卸载覆盖层 |

> [!WARNING]
> 以上均为**默认关闭的实验性车机修改**，仅在 **2021 款 Model 3 Intel Atom (MCU2) · 固件 2026.2.11** 上验证过。行车时观看视频、行车时使用个性喇叭可能分散驾驶员注意力并可能违反当地法规；座椅调节、哨兵远程切换与软重启请在停车 P 挡使用。OTA 屏蔽为尽力而为，不取消已经预约/安装的更新。仅在合法、安全的前提下自担风险使用，本仓库**不提供任何获取 root 的方法**。

---

## 工作原理

```text
 小米手机 — 系统自带 CarWith（ICCOA CarLink）
        │
        ├── USB AOA（libusb，带 xHCI 冷却保护）─────────────────┐
        │                                                       │
        └── 5 GHz Wi-Fi ── cw0 SoftAP + DHCP                   │
             ▲ 通过 BSA BLE 广播（0xFCFB）发现车机              │
             │                                                  ▼
   ┌─────────────────────────────────────────────────────────────────────┐
   │  carwith-link（ICCOA 会话、鉴权、RTP/MPEG-TS、UIBC/触摸）           │
   │      ├─ H.264 → FFmpeg + Intel VAAPI iHD → X11 Pixmap              │
   │      ├─ AAC   → FAAD2 → ALSA（app_out_chromium / app_out_media）    │
   │      └─ 从 settings.conf 读取设置命令 ◄───────────┐                │
   └───────────────────────────────────────────────────┼─────────────────┘
                                                       │
   carwith-rootd（托管 / 状态 / 回滚）                  │
   carwith-view  （X11 视频合成 + CW Settings 界面 + 触控/手势）
       ▲                                               │
       │ X11 root properties / QtCarTouch              │
   QtCar 插件：libCarWithView.so、libCarWithSettings.so、carwith_sched4.so
       ├─ 应用栏入口 + 布局控制（全屏/分屏、倒车让出）
       └─ 方向盘媒体键（左轮上一曲/下一曲/播放暂停）

   Windows：TeslaCarWith-Manager.exe ── 已有 SSH ──► carwith-rootd + 部署/卸载脚本
```

### 源码目录

| 路径 | 内容 |
| --- | --- |
| [`src/common/`](src/common) | 固件兼容常量（Build ID、ABI/偏移检查）、X11 IPC atoms、`carwith-ctl` 辅助工具 |
| [`src/stage4/`](src/stage4) | 车机端主体：CarLink/AOA 链路管理、VAAPI 视频、ALSA 音频、X11 合成与主页/设置界面、平台适配、诊断探针 |
| [`src/stage5/`](src/stage5) | 5 GHz SoftAP + DHCP/NAT 辅助代码、BSA BLE 广播；蓝牙/Wi-Fi 冒烟探针 |
| [`src/plugin/`](src/plugin) | QtCar `LoadPlugin` 入口、布局控制器、原生触控辅助、方向盘媒体键桥接、设置页 AppView 插件 |
| [`src/inject/`](src/inject) | `ptrace_call` 辅助程序与进程内 QtTimer 调度插件 |
| [`src/rootd/`](src/rootd) | `carwith-rootd` 托管进程与回滚记录 |
| [`src/manager_win/`](src/manager_win) | 独立 Windows 安装/卸载图形界面 |
| [`scripts/`](scripts) | 部署、幂等卸载、可选的开机恢复、持久化数据清理脚本 |
| [`assets/`](assets) | 应用图标与特斯拉应用入口描述文件 |
| [`docs/`](docs) | 构建指南、界面预览、赞赏码原图 |
| [`build_stage4.py`](build_stage4.py) | 用 Zig 交叉编译车机运行包，检查 ELF/AVX/导出符号并打包 |
| [`build_manager_exe.py`](build_manager_exe.py) | 把构建好的运行包与脚本嵌入 Windows 管理器 exe |

---

## 从源码构建

详见 [构建指南（简体中文）](docs/BUILD.zh-CN.md) · [Build guide (English)](docs/BUILD.md)。

在 Windows 上快速开始：

```powershell
py -3.13 -m pip install -r requirements-build.txt
# 自行准备合法授权的车机头文件/链接库，放到 deps/sdk、deps/qt4、deps/syslibs
# 或使用文档中说明的环境变量指定路径。
git clone https://github.com/luanqibazao0123-bot/touareg-iccoa.git third_party/touareg-iccoa
git -C third_party/touareg-iccoa checkout 5c1d5f93759938e4ccda8a80a41ca8118ae99966
git -C third_party/touareg-iccoa apply ../../docs/patches/iccoa_session_idr_gate.patch
$env:ZIG = "C:\path\to\zig.exe"    # Zig 0.14.1
py -3.13 .\build_stage4.py
py -3.13 .\build_manager_exe.py
```

产物（已加入 `.gitignore`，不进入源码仓库）：`build/carwith-0.1.0/`、`build/carwith-stage4-0.1.0.tar.gz`、`dist/TeslaCarWith-Manager.exe`。

**本仓库不包含：** Zig、原厂车机固件、Qt 4.8.7 或特斯拉系统库、从车机提取的头文件与链接桩、预编译产物、转储、日志、备份、SSH 密钥或用户配置。构建所需的原厂头文件/库需你从自己合法获得的固件中准备。发布前已经用 Zig 0.14.1 在清理后的源码树上重新完整构建成功（ELF x86-64，无 YMM/ZMM AVX 指令，所需导出符号齐全）。

---

## 兼容性与限制

| 项目 | 已验证的参考环境 |
| --- | --- |
| 车辆 | **2021 款特斯拉 Model 3** |
| 车机计算单元 | **Intel Atom（MCU2）**：Intel Atom A3950 @ 1.60 GHz，Intel HD Graphics 505 / `iHD` VAAPI |
| 车机版本 | **2026.2.11**（`TeslaMusic/feature-2026.2.11-605-882e7692ee`），基于 Qt 4.8.7 的 `QtCar` |
| 系统用户态 | Buildroot Linux（glibc 2.38 目标），X11 |
| 手机 | 支持 CarWith（ICCOA CarLink）的小米手机；**具体手机型号与系统版本不属于本仓库内容** |

- **其他车辆、年款、配置、硬件版本、固件版本、手机或地区均未验证，请自行测试。** 尤其是 MCU3 / AMD Ryzen 车机，二进制与偏移量完全不同。
- Build ID 校验是**按固件版本**的。一次 OTA 升级通常就会让插件拒绝加载，直到重新验证偏移量/ Build ID；这是有意设计的安全行为。
- 本项目是**车机端接收器**，依赖手机已有的 CarWith 协议栈；不附带小米软件，不提供手机端虚拟机，也不能把普通手机变成 CarPlay/Android Auto。
- 无线性能取决于无线环境、手机固件和车机热点。预览图中的 30 fps 只是界面显示示例，实际帧率由连接动态决定。
- 这是实验性研究项目，不是成熟零售产品。部署前请先审阅源码。
- 预览图是文档渲染，不代表某一次实车测试结果；分享实车结果时请用你自己的照片替换。

---

## 隐私、清理与问题反馈

本公开源码树是**重新整理的干净副本**，不是把私有工作目录直接过滤后上传。

- **已移除：** 车辆识别信息（VIN/序列号/设备 ID）、个人手机型号名称、原个人热点密码、SSH 密钥、账号凭据、车机与手机原始日志、固件/ELF 转储、截图与备份、构建产物、本地工具链、从特斯拉固件提取的文件、上游参考仓库、阶段报告与个人绝对路径。
- **已替换：** 原作者的热点密码改为公开占位值 `246813579`；手机默认显示名改为通用的 `Xiaomi Phone`；构建脚本中的路径改为相对仓库路径，不再包含作者电脑目录。
- **未包含：** 任何获取 root 的方法。
- 代码运行需要的通用协议与基础设施常量仍然保留（例如项目自用的 SoftAP 地址 `192.168.77.1`、车辆内网保护网段 `192.168.90.0/24`、ICCOA 端口与 UUID 等）。

在 Issue 中贴日志或截图前，请**抹去 VIN、设备序列号、手机名、IP/MAC、SSID、密钥及任何个人信息**。运行日志可能包含 USB 序列号、MAC 地址与设备名。不要上传 `/mnt/persist_new/backup/` 的原始备份或其它原厂分区数据。

问题与 Bug 反馈请使用 GitHub Issues，并附上车型/年款、车机 CPU 类型、车机版本、手机型号/系统版本以及脱敏后的问题描述。不提供其它联系方式或私下支持。

---

## 致谢与第三方软件

CarWith to Tesla 建立在开放研究与开源工作之上，详见 **[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)**。

- **[luanqibazao0123-bot/touareg-iccoa](https://github.com/luanqibazao0123-bot/touareg-iccoa)** —— 提供 ICCOA CarLink 协议/会话/AOA/加密核心，构建时编入 `carwith-link`（GPL-2.0）。本仓库不打包它的源码；构建指南固定了验证过的提交。
- **[XiaoMiku01/allplay-tesla](https://github.com/XiaoMiku01/allplay-tesla)** —— 在 Intel Atom QtCar 上运行第三方投屏客户端的先例，包括原生 QtCar 插件、布局控制、触控与方向盘拦截思路（GPL-3.0）。本项目沿用同类原生插件路线来实现 CarWith。
- **[DooperJ/tesla-apviz-models](https://github.com/DooperJ/tesla-apviz-models)** —— Atom MCU2 原生全屏可视化 UI 开关思路参考（本项目仅实现纯内存全屏 UI 开关，不含 3D 车模替换）。
- **[981773252/tesla-cn-live-camera-mod](https://github.com/981773252/tesla-cn-live-camera-mod)** —— 哨兵模式远程实时摄像头与手机端 LSPosed 模块思路参考。
- **FAAD2**（AAC 解码，GPL-2.0）与 **mbedTLS**（加密，Apache-2.0 OR GPL-2.0-or-later），经由 ICCOA 依赖引入。
- **FFmpeg / libavcodec、libva、libusb、ALSA、X11、XRender、Cairo** —— 目标系统已有或链接期使用的系统库。
- **Broadcom BSA**（`libbsa.so`）—— 运行时调用特斯拉原有的蓝牙协议栈 ABI，不随仓库分发。
- 构建辅助：**Zig 0.14.1**、**Capstone**、**pyelftools**、**Pillow**。

感谢开源社区与相关研究作者的先前工作。

---

## 许可证

本仓库中的原创代码以 **GNU General Public License v3.0** 发布，见 [LICENSE](LICENSE)。第三方依赖保留其各自许可证（见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)）；仓库不包含任何第三方固件或二进制。

---

## 免责声明

本项目是独立的爱好者研究项目，**与特斯拉、小米、ICCOA/CarLink 联盟、博通及任何整车/手机厂商均无关联，也未获其赞助或认可**。所有商标归各自权利人所有。

请仅在你拥有或有权合法修改的车辆与软件上使用，并确认所在地区允许此类修改。安装或运行本代码可能影响车机、车辆功能、网络连接与质保；合规、安全与一切后果由你自行承担。务必在停车状态下测试，切勿在驾驶过程中操作投屏/调试界面。软件按 **“现状（AS IS）”** 提供，不附带任何明示或默示担保。

---

## ❤️ 支持与赞赏

如果 CarWith to Tesla 对你有帮助，欢迎请作者喝一杯咖啡。下面保留作者之前项目中两张赞赏码原图。

<p align="center">
  <img src="docs/images/sponsor_qr.png" alt="微信赞赏码原图 —— 来自 Tesla-CarWith-Box" width="280" />
  &nbsp;&nbsp;
  <img src="docs/images/sponsor_p4can.jpg" alt="微信赞赏码原图 —— 来自 P4can" width="280" />
</p>

<sub>之前的两个项目使用的是同一张微信赞赏码，这里保留了当时的两份原始图片文件。感谢支持！</sub>
