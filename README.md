# 乒乓对决 · PingPongDuel

一个用 **C++ / OpenGL 3.3** 从零写的 3D 乒乓球游戏：有球台、木椅、记分牌和会挥拍的小人，能单机打 AI，也能开房间和同学联机，最多 4 个人轮流上场。

![主菜单](docs/screenshots/menu.png)

## 有什么

- **单机对战**：四档 AI 强度（入门 / 简单 / 普通 / 困难），11 分制、领先 2 分获胜、每 2 分发球换人
- **3D 场景**：自建场景图 + 网格生成，Phong 光照、地面投影、灯泡吊灯、七段数码管记分牌
- **击球不是「按键就得分」**：球必须先在自己半场弹一下才能打，拍面位置和挥拍时机都参与判定，9 个击球键对应「高球 / 正常 / 扣杀」×「左 / 中 / 右」三种落点
- **表情头像 / 球色 / 拖尾色**可换，联机时对面看到的是你自己的头像
- **两种联机**：同一局域网直连；异地走 TCP 中继服务器 + 6 位房间号
- **4 人房间**：两人先打，其余人坐场边长椅观战（镜头可绕球桌环绕），一场打完赢家守擂、输家下场排队、队首顶上
- **房间赛制可选**：单局制 / 3 局 2 胜 / 5 局 3 胜 / 7 局 4 胜，建房时定
- **大厅可见状态**：四行座位表（场上 / 排队 / 空位），右上角三格信号显示到中继的往返延迟
- 联机赛末按 Enter 只是「提议再来一局」，**必须对面按 Y 同意**才会重开，避免两边比分错位

![房间大厅](docs/screenshots/lobby.png)

![观战视角](docs/screenshots/spectate.png)

## 操作

| 按键 | 作用 |
| --- | --- |
| `W` `A` `S` `D` | 移动 |
| `R` `F` `V` | 发球（左 / 中 / 右） |
| `U` `J` `M` / `I` `K` `,` / `O` `L` `.` | 高球 / 正常 / 扣杀 × 左 / 中 / 右 |
| 鼠标拖动 | 转视角（观战时环绕球桌） |
| `Shift` + 方向键 / `W` `S` | 微调相机 |
| `Backspace` | 复位相机 |
| `滚轮` | 观战时拉近拉远 |
| `F1` / `F2` / `F12` | 击球范围 / 帧率 / 截图 |
| `Enter` / `Esc` / `Tab` | 开局 / 退出或返回 / 回主菜单 |

## 联机怎么玩

**同一 WiFi**：一方「联机 → 创建房间」，把屏幕上的本机 IP 念给对面，对面填 IP 加入，两人各按 Enter。

**异地**：需要一台跑中继的机器（自己电脑就行）。

1. 房主装 Python 3 和 [cpolar](https://www.cpolar.com/)（免费），执行一次 `cpolar authtoken <你的 token>`
2. 双击根目录的 `一键开房.bat`：自动起中继、起隧道、把公网地址复制到剪贴板、打开游戏
3. 房主「服务器联机」→ 填地址 → 选赛制 → 创建房间，拿到 6 位房间号
4. 其他人填同一个地址 + 房间号进房，房主点「开始比赛」

详细步骤（含备选方案和排错）见 [远程联机使用说明.md](远程联机使用说明.md)。

> 中继 `服务器/relay_server.py` 只做「按房间号转发字节」，不跑游戏逻辑、不存数据；游戏本身是**主机跑物理、其他人跟随快照**的架构，所以延迟取决于到中继的往返时间。

## 编译

依赖 **glad / glfw3 / glm**（用 vcpkg 装），Windows + MSVC 已验证。

```bash
git clone https://github.com/zjn55/pingpong-duel.git
cd pingpong-duel

# 需要先装好 vcpkg 并设置 VCPKG_ROOT
vcpkg install glad glfw3 glm

cmake -S 源代码 -B build
cmake --build build --config Release
```

产物在 `build/Release/PingPongDuel.exe`，资源（`assets/`、`shaders/`）由 CMake 自动复制到同目录，直接双击即可运行。

关掉联机功能可以 `-DENABLE_NET=OFF`，`src/net` 下的 UDP/TCP 实现不参与编译，其余玩法代码不用改。

## 目录

```
源代码/
├─ main.cpp            入口、窗口、输入回调、主循环
├─ Camera.cpp / TriMesh.cpp / InitShader.cpp / glad.c
├─ include/            公共头文件
├─ assets/  shaders/   贴图、音效、着色器（构建时自动拷到 exe 旁边）
├─ src/
│  ├─ core/            场景图、光照、Globals、渲染
│  ├─ world/           小球、小人骨架与动画、球台、长椅、记分牌
│  ├─ game/            规则、移动、击球判定、相机、外观
│  ├─ ui/              菜单与 HUD（预渲染中文贴图 + 2D 图元）
│  ├─ net/             联机：协议、UDP 直连、TCP 中继、锁步与快照
│  └─ audio/           软件混音（waveOut）
服务器/relay_server.py 中继服务器（Python 3，标准库，无第三方依赖）
工具脚本/               贴图与音效生成脚本（PowerShell）
tests/                  联机端到端自检脚本
打包.ps1                一键生成可分发目录 + zip
```

音效由 `工具脚本/` 里的脚本合成，锣声等少量素材取自 CC0 音源；中文与数字贴图用脚本预渲染成 PNG，运行时按 2D 图元贴到屏幕上；PNG/JPG 解码使用 stb_image（Public Domain，可选 MIT）。