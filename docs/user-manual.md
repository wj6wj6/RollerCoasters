# RollerCoasters 使用手冊（User Manual）

這份手冊給第一次使用的人與評分助教：怎麼啟動、每個畫面在做什麼、怎麼編輯與存讀軌道、怎麼切換各種效果。
所有按鍵都是預設值，可以在 Esc →`Controls...` 改（見第 12 節）。更細的行為說明在 [README](../README.md)，技術細節在 [技術文件](tech-document.md)，評分項目與展示方式的對照在 [評分對照](grading-map.md)。

## 1. 安裝與啟動

| 平台 | 啟動方式 |
|---|---|
| Windows 10／11 x64 | 執行 `RollerCoasters.exe`（建置見 README「建置與啟動」：Visual Studio 開資料夾，preset 選 `x64`／`Release`） |
| Linux（X11，Wayland 經 XWayland） | `cmake --preset linux && cmake --build --preset linux-release`，執行 `out/build/linux-app/Release/RollerCoasters` |

- 建議用 **Release** 版展示；Debug 沒有最佳化，世界載入與畫面會慢上數倍。
- 程式旁的資料夾：`TrackFiles\`（軌道檔）、`data\`（設定、按鍵、世界存檔）、`texturepacks\`（材質包）、`assets\`（高度圖）。
- 第一次進入世界會生成約 1000 萬格方塊並存到 `data\saves\`，之後直接讀檔（Release 約一兩秒）。
- 繪圖後端：預設 Vulkan，開不起來時自動改回 OpenGL。**課程要求 OpenGL，評分時請在 Esc →`Video Settings`→`Renderer` 選 `OpenGL`**（或命令列 `--renderer opengl`），選了會問要不要重開。

## 2. 標題畫面與世界

啟動後是方塊遊戲風的標題畫面：

| 按鈕 | 作用 |
|---|---|
| `Play` | 列出世界：`Grand Tour Island`（島、海與 62 點的繞島軌道）、`Flat Island`（平坦草地，蓋自己的軌道）或 `Light the Archipelago`（第 11 節，只有 Vulkan）。選一個按 `Play Selected World`（或雙擊、Enter） |
| `Auto Ride` | 自動展示：沿 Grand Tour 跑一圈（約 3 分鐘），自動切換車頭與追車視角，跟著一顆小光走完一個故事，途中有巨龍、鯨魚、火山噴發、TNT 礦車與煙火（第 10 節） |
| `Light the Archipelago` | 直接進入同名的世界。遊戲：開著列車往想去的地方鋪軌，沿著舊時代的鐵路走遍七個區域，把光帶回來（第 11 節，只有 Vulkan） |
| `Load Track...` | 先選軌道檔再進世界 |
| `Options...` | `Video Settings`、`Controls` |
| `Quit` | 結束程式 |

進入世界後畫面全是場景：左上角列出主要按鍵，下方是九格快捷欄，**Esc 打開選單**（子畫面按 Esc 回上一層）。

## 3. 快捷欄與常用按鍵

| 按鍵 | 作用 |
|---|---|
| `1` `2` `3` `4` `5` | 相機：World、Train、Chase、Top、Fly |
| `6`（或 F4） | Edit 開關：顯示並可編輯控制點 |
| `7` | 新增控制點（移到軌道上出現黃色預覽點，左鍵放下） |
| `8`／`Delete` | 刪除選取的控制點 |
| `9`／`P` | 列車開始／停止（Run） |
| `T` | 停住／恢復時間（`World`→`Freeze Time`）；相機照樣能動 |
| `[`／`]` | 速度減少／增加 0.5（0–10） |
| `Ctrl+Z`／`Ctrl+Y` | 復原／重做（最多 200 步） |
| `V` | 海面波浪模式輪替：`Gerstner` → `Height Map` → `Wave Equation` → `Blend` |
| `B` | 丟一顆石頭到滑鼠指到的海面（激起波動方程的漣漪） |
| F1 | 隱藏／顯示提示與快捷欄（截圖用） |
| F3 | 效能畫面：FPS（含補幀後的）、1% low、瓶頸、每幀 CPU／GPU 各階段時間、記憶體 |
| F11 | 全螢幕開關 |

## 4. 相機

| 相機 | 說明與操作 |
|---|---|
| World（`1`） | 自由環繞。左鍵或右鍵拖曳空白處旋轉；滾輪縮放；Alt + 左鍵拖曳平移；觸控板雙指旋轉、捏合縮放；Shift + 左鍵雙擊重設 |
| Train（`2`） | 坐在車頭第一人稱，視線跟著列車前進與轉彎。拖曳畫面轉頭（左右一整圈、上下 85 度），雙擊或 `R`／`Home` 回正前方 |
| Chase（`3`） | 第三人稱追車，在最後一節車後上方；拖曳繞列車轉（像方塊遊戲 F5），會避開岩壁不穿模 |
| Top（`4`） | 正上方正交投影（top-down view），整座島都在畫面內 |
| Fly（`5`） | 方塊遊戲的觀察者模式：點畫面鎖定滑鼠，W/A/S/D 移動、空白鍵上升、Shift 下降、Ctrl 加速，滾輪調速度，`F` 轉向列車 |

`Camera` 選單另有 `FOV`（30–120 度）與 `Fly Speed`。

## 5. 列車與行駛（Esc →`Ride`）

- `Run`：開始／停止（同 `P`）。
- `Speed` 滑桿：0–10（同 `[`／`]`）。
- `Arc Length`：開＝依弧長等速前進；關＝依參數 u 前進，控制點疏的地方會跑得快、密的地方慢，可以直接看出差別。
- `<< Step Back`／`Step Forward >>`：停車時手動前後移動列車。
- `Smooth Train`：用 Catmull-Clark 細分曲面把方塊礦車與乘客變圓滑（預設關）。`Level` 選細分 1–3 次，`Cage` 畫出控制網格（黃線）與細分後的網格線（青線）；下方的數字是整列車的三角形數。用 Chase 或 Fly 相機靠近看最清楚。
- 列車：發光的熔爐車頭加 5 節礦車，每節各自沿軌道轉向；乘客上坡扶車、下坡舉手、轉彎側傾。

## 6. 編輯軌道（Esc →`Track`）

先按 `6` 打開 `Edit`（World、Top、Fly 相機下可編輯）。想從空白開始：`Track`→`Reset Track`（平坦草地島、四點起始軌道）。

| 動作 | 操作 |
|---|---|
| 選取 | 左鍵點控制點（變橘色並出現移動把手）；沒有中鍵的觸控板按 `C` |
| 移動 | 拖紅／綠／藍箭頭沿 X／Y／Z 移動；拖小方塊在平面內移動；直接拖點則平行畫面移動。或按 `G`，再按 `X`／`Y`／`Z` 鎖軸，左鍵／Enter 確定、右鍵／Esc 取消；按住 Ctrl 以 1 單位吸附 |
| 傾斜（改上方向） | `R`，同樣可鎖軸；Ctrl 以 5 度吸附；選單 `Roll +X`／`Roll -X`／`Roll +Z`／`Roll -Z` |
| 新增 | `7`，在軌道上點一下，新點插在前後兩點之間，軌道形狀幾乎不變；按住可直接拖 |
| 刪除 | `8`、`Delete` 或 `X` |
| 微調 | 選單 `Track` 的 X／Y／Z 加減按鈕 |
| Fly 建造 | Fly 相機、`Edit` 開、滑鼠鎖定：左鍵敲掉準心對到的點、右鍵在準心前的黃點放新點、`G` 拿起再放下、滾輪調遠近 |

`Track` 選單其他項目：

- `Spline`：`Linear`（C0）、`Cardinal Cubic`（C1，通過控制點）、`Cubic B-Spline`（C2，預設）。
- `Adaptive`：依曲率自適應細分軌道（彎道密、直線疏）；`Samples` 把取樣點畫出來，對照固定取樣與自適應的差別。
- `Undo`／`Redo`、`Load...`／`Save...`（打開 `Load Track`／`Save Track` 畫面）、`Reset Track`。

## 7. 存讀軌道

- `Save Track`：輸入檔名（自動補 `.txt`）或點清單裡的檔案沿用名稱，按 `Save`；同名會先問要不要取代。
- `Load Track`：列出 `TrackFiles\` 裡的 `.txt`，點一個按 `Load`（或雙擊）。`Open Folder` 開檔案總管。
- 也可以把 `.txt` 直接拖進視窗，會複製進 `TrackFiles\` 並選好。
- 檔案格式與課程框架相同：第一行是點數，之後每行 `x y z [ox oy oz]`（位置與上方向）。格式錯誤時顯示原因並保留目前軌道。

## 8. 水面（Esc →`World`）

| 項目 | 說明 |
|---|---|
| `Waves`（`V`） | `Gerstner`（8 組 Gerstner 正弦波）、`Height Map`（課程 200 張高度圖做成 3D 貼圖、三層疊加）、`Wave Equation`（GPU 上解二維波動方程）、`Blend`（三者合一，預設） |
| `B` | 丟石頭激起漣漪；列車穿過海面與雨滴也會激起（`Wave Equation`／`Blend`） |
| `Reflect` | `Scene`（預設）：多 pass 場景反射（鏡射相機）＋ SSR ＋ 水下場景折射；`Sky`：只用天空環境貼圖做反射與折射 |
| 焦散 | 白天在淺海或潛到海底就看得到（Grand Tour 的海底段、或 Fly 飛到水下） |
| `Water` | 海面開關 |
| `Rain` | 下雨：雨絲、水面雨滴漣漪、地面逐漸變濕並反射景物 |
| `Time` | 0–24 時，日出、正午、黃昏、夜晚（極光、燈籠） |
| `Scenery` | 開＝方塊島；關＝平坦草地島 |
| `Texture Pack` | 切換材質包（第 9 節） |

## 9. 畫質與材質包

- Esc →`Video Settings`：最上面 `Graphics` 選預設檔（`Classic` 是課程框架的固定光源，`Low`／`Medium`／`High`／`Ultra`），同一頁還有 `Max FPS`、`Lighting`、`Fullscreen`、`Renderer`、`Style`。細項分成幾頁：
  - `Light & Shadows...`：`Shadows`、`SSAO`、`Bloom`、`God Rays`、`Block Reflections`、`Headlight`。
  - `Water & Sky...`：`Water Reflections`、`Underwater`、`Particles`、`Clouds`。
  - `DLSS & Scaling...`：`DLSS`、`Frame Generation`、`Render Scale`。
  - `Ray Tracing...`：`RT Shadows`、`RT Reflections`、`RT Indirect Light`、`Path Tracing`。
  - `Materials...`：特殊材質的參數。
- `Style`：非寫實畫風，`Natural`、`Toon`（色階描邊）、`Sketch`（鉛筆素描）、`Painterly`（油畫），只有 OpenGL（`--renderer opengl --style toon`）。
- `Materials...`：金、鐵、鑽石、水晶、玻璃、冰、雪、岩漿各有 Roughness、Metallic、Clear Coat、Sparkle、Iridescence 等滑桿；平坦島北邊有展示台。
- 光線追蹤（要 Vulkan 與支援的顯卡，例如 RTX；不支援時按鈕變灰並寫原因），四個開關都預設關，不受 `Graphics` 影響：
  - `RT Shadows`：太陽陰影在任何距離都準確，離得越遠越柔。
  - `RT Reflections`：水面、濕地與金屬照得到整個世界，畫面外的也有。
  - `RT Indirect Light`：天空的光與旁邊東西反射過來的陽光；屋簷下與牆角變暗，紅色峽谷的陰影帶紅色。
  - `Path Tracing`：截圖用。按 `T` 停住時間、相機不動，畫面一張一張重算並平均，下方顯示 `Path tracing: N samples`，越等越乾淨；按 F1 藏起介面後截圖。
- 材質包：把方塊遊戲 Java 版資源包（`.zip` 或資料夾）放進 `texturepacks\` 或直接拖進視窗，在 `World`→`Texture Pack` 點選，立即換上（方塊、軌道、列車、海洋生物與動物）。

## 10. Auto Ride 展示

標題畫面的黃色 `Auto Ride`，或在 Grand Tour 的 Esc 選單按 `Cinematic`：

- 故事「帶光回家」：一顆小光在車頭前帶路，從雪山、火山、櫻花林、巨鯨與晶石各得到一種顏色，被黑龍嚇過、在海底隧道熄滅過，最後把五種顏色變成海灣的煙火，黑龍也跟著它回來。畫面下方有英文字幕。
- `P` 暫停／繼續；`F5` 接手並切換車頭／追車視角；`F6` 恢復自動運鏡；`F1` 隱藏或顯示字幕；`M` 靜音；Esc 結束並恢復原設定。
- 車速依軌道高差與慣性計算：上坡減速、下坡加速、急彎提前減速。
- 命令列：`--tour-elapsed 135.5 --director` 從珊瑚礁段開始。

## 11. Light the Archipelago（點亮群島）

世界熄滅了。開著列車沿舊時代的鐵路走，或鋪出自己的軌道。光照過的地方恢復顏色，而且不會再熄滅。

地圖是 6,400×6,400 單位的海，有七個區域：`Glimmer Town`（中央的小鎮、運河與麥田）、`Tide Harbour`（漁港與海上車站）、`Misty Ridge`（溫泉山與大瀑布）、`Red Canyon`（紅色礦區與火山）、`The Tea Coast`（茶山、水田與竹林）、`The Sunken Beach`（沉到海底的沙灘）、`Cloud Peak`（雲上的天文台）。每個區域有一盞熄滅的大燈，另外共有 38 個可以找到的地方。先去哪裡、走哪條路都可以。

| 按鍵 | 作用 |
|---|---|
| `W`／`S` | 油門往上／往下一段，一次一段：`R` 倒車、`0` 停、`1` 慢、`2` 巡航、`3` 全速 |
| `X` | 急煞，距離約是一般煞車的一半 |
| `C` | 關掉引擎滑行，再按一次（或 `W`）接回；下坡能衝得比全速還快，上不去會往回滑 |
| `Shift` | 蒸汽衝刺，再按一次提早停 |
| `E` | 下車（慢下來時，或在錨點旁） |
| `Space` | 行進中跳車，在空中再按一次開滑翔傘 |
| `H` | 汽笛：叫醒附近的海燈，並顯示各盞大燈在哪個方向 |
| `A`／`D` | 岔路走左邊／右邊 |
| `R` | 調頭；行進中會先停下，轉過去再開 |
| `Tab`／`B` | 派出工程無人機鋪軌，再按一次回來 |
| 左鍵 | 鋪軌到準星指的地方；在列車上從軌道的盡頭往看的方向鋪，不用停車 |
| 右鍵 | 在列車上：復原上一步 |
| 滾輪 | 新軌道的終點抬高或降低，0 到 80 |
| `Ctrl`+`Z`／`Ctrl`+`Y` | 復原／重做 |
| `F` | 開關：軌道自己跟著視線一路鋪下去，不用按左鍵 |
| `M` | 開關地圖 |
| `V`／`F5` | 切換第一人稱與車後視角 |
| `G` | 開關到處看：鏡頭自己飛出去，滾輪調速度，可以穿過任何東西，最高飛到 3,000（雪山山頂約 680） |
| `Esc` | 先退出地圖、到處看或無人機；都沒開時才是選單 |

**步行、滑翔與游泳**

| 按鍵 | 作用 |
|---|---|
| `W` `A` `S` `D`、`Shift` | 走、跑；一格高的地方直接走上去 |
| `Space` | 跳；在空中開或收滑翔傘；水裡是躍起 |
| `E` | 站在列車開得到的軌道旁：上車，列車會到那裡 |
| 按住 `R` | 叫列車開到最近的錨點；在水裡是回到最近的軌道 |
| 按住 `F` | 預覽錨點，或從上一個錨點過來的軌道，放開就設；右鍵取消，滾輪改高度 |
| `B` | 朝水面丟石頭 |
| `V`／`G`／`M`／`Tab` | 從背後看自己／到處看／地圖／無人機 |

滑翔時 `W` 俯衝、`S` 減速、`A`／`D` 或滑鼠轉向，溫泉等熱的地方上方有上升氣流。掉多高都不會受傷，也不會溺水。

**工程無人機（`Tab`）**

`W` `A` `S` `D` 飛，`Space`／`Shift` 升降，`Ctrl` 加速。只飛得到你和每個連通錨點周圍 160 單位的訊號範圍，藍線是邊緣，軌道也只能鋪在裡面；鋪得越遠，就飛得越遠。

1. 指著任何錨點或任何一段軌道，亮起白圈後按左鍵，它就變成橘色的起點。不只盡頭，軌道中間也可以，那裡會變成岔路。
2. 指著要去的地方，預覽就是鋪好的樣子，下面寫著長度。按左鍵鋪上，新的終點自動成為下一個起點。
3. 指著別的錨點或軌道時會顯示 `joins`，按左鍵就接在一起。接回自己後面就是一個環。
4. 右鍵拆掉選取的錨點或軌道，指著別處時只是放開選取。沒有選取的東西不會被拆掉，舊鐵道也拆不掉。拆掉可以復原。
5. 沒有選起點時指著空地按左鍵，會先立一個錨點，之後再接過來。

- 預覽綠色是好走的路，黃色是陡坡（往下衝會很快），紅色鋪不了，紅圈是卡住的位置，準星下寫著原因。
- 錨點的燈暖色表示接到列車開得到的軌道，暗的還沒接上。
- 一次最長 960 單位，中間會自動補上錨點。

- 地平線上閃爍的藍光是大燈。按 `H` 會顯示方向；距離數字只在開著 `F3` 時出現。小小的 `?` 是附近還沒找到的地方，開過去就找到了。
- 蒸汽（油門下方的藍條）給衝刺與全速用。滑行時補得最快，慢慢開也會補，找到地方多三成，點亮大燈直接補滿。用完會自動退回巡航。
- 上坡會慢下來，段數越高掉得越少。過彎太快或急煞時車輪會冒火花。
- 列車靠近大燈，車上的光會流過去。越快越亮，所以從高處衝下來最有效。慢慢多開幾趟也點得亮。
- 每點亮一盞大燈，列車就快一點，天也亮一點，附近一大片恢復顏色；最後一盞亮了，整個世界都醒過來。
- 有些地方有人在等，找到就多一節車，車上的光也暗得比較慢。
- 舊時代的鐵路是完整的：從 Glimmer Central 出發，不鋪任何軌道就能繞過七個區域，也能開上 Cloud Peak 的山頂、開進海底的玻璃隧道。繞完全部約 6 分鐘。
- 有些地方離鐵路很遠，例如 The Harbour Light。從任何一段舊軌道岔出去，自己鋪過去。
- 軌道自己轉彎、爬坡、架橋、挖隧道、從別的軌道上方跨過。
- 岔路不會停下來問：預設走比較直的那邊，選過就走上次選的。箭頭出現時按 `A`／`D` 改；開過頭了，倒車退回岔口前可以重新選。
- 舊鐵路的每個岔口都是三角形，從哪個方向來都有兩邊可以選。附近沒有岔路時用 `R` 調頭。
- 地圖（`M`）上橘線是列車接下來要走的路，橘點是岔路；灰色是還沒醒的地方，去過的區域才有名字和 `?`；白點是舊時代的車站。
- 進度自動存在 `data\expedition.txt`，下次從停下的地方繼續。Esc →`Start Again` 重新開始。

## 12. 自訂按鍵與其他

- Esc →`Controls...`：照方塊遊戲 Key Binds，每個指令有主要與第二個按鍵，衝突顯示紅字；設定存在 `data\keybinds.txt`。
- 設定（畫質、Renderer）存在 `data\options.txt`，下次沿用。

## 13. 常用命令列參數

接在執行檔後面，方便直接進到要展示的畫面：

| 參數 | 作用 |
|---|---|
| `--renderer opengl\|vulkan` | 繪圖後端 |
| `--camera world\|train\|chase\|top\|fly` | 起始相機 |
| `--track <file>` | 載入軌道檔 |
| `--journey <秒>` | 點亮群島，由程式自己玩到這一秒再繼續 |
| `--scenery on\|off` | 方塊島或平坦草地島 |
| `--waves gerstner\|heightmap\|equation\|blend` | 波浪模式 |
| `--reflect scene\|sky` | 水面反射方式 |
| `--time <0-24>`、`--rain on\|off` | 時間、下雨 |
| `--u <位置>` | 列車起始位置（例如 `--u 14 --camera chase` 在海底） |
| `--graphics classic\|low\|medium\|high\|ultra` | 畫質預設檔 |
| `--adaptive on\|off`、`--samples on\|off` | 自適應細分、顯示取樣點 |
| `--smooth-train off\|1\|2\|3`、`--cage on\|off` | 圓滑列車的細分次數、控制網格 |
| `--ray-shadows on\|off`、`--ray-reflections on\|off`、`--ray-light on\|off` | 光線追蹤的影子、反射、間接光（Vulkan） |
| `--path-tracing on` | 路徑追蹤，同時停住時間（Vulkan） |
| `--pack <zip 或資料夾>` | 材質包 |
| `--help` | 列出全部參數 |

## 14. 疑難排解

| 狀況 | 處理 |
|---|---|
| 畫面一片黑或閃退 | 改用 `--renderer opengl`；更新顯示卡驅動 |
| 進世界很慢 | 用 Release 版；第一次生成後會存檔，下次就快 |
| 世界看起來是舊的 | 刪掉 `data\saves\` 強制重新生成 |
| 中文輸入法擋住 W/A/S/D | 不會：程式依實體按鍵位置讀取，也會關掉輸入法 |
| 軌道檔讀不進來 | 畫面會顯示原因（點數不合法、某行缺 x y z），目前軌道保留 |

## DLSS 與 DLAA

在 Windows 搭配 RTX 顯卡和整合 NGX 的版本，選 `Vulkan` 與 `Lighting: Shader`，再按 `Esc → Video Settings → DLSS & Scaling`。第一排左邊可切換 DLSS，右邊顯示實際狀態。想保留原生解析度可選 DLAA。想減少內部渲染像素可從 Quality 開始，再依序試 Balanced、Performance、Ultra Performance。模式會記住，改 Graphics 預設檔不會改掉它。

選 Off 或看到 Fallback 時，程式沿用 Render Scale。Path Tracing 在時間暫停並開始累積樣本時會暫停 DLSS。OpenGL、Classic 和未整合 NGX 的版本使用原來的渲染方式。

## Frame Generation

使用 Windows x64、支援 DLSS-G 的 RTX 顯卡、相容驅動及已開啟的硬體加速 GPU 排程（HAGS）。版本須包含 Streamline。選 Vulkan 與 Shader，進入 `Esc → Video Settings → DLSS & Scaling`，切換 `Frame Generation`。預設關閉。首次從 Off 切換到任一倍率會詢問是否立即重啟，選 No 會儲存設定，等下次啟動再載入。離開前請先儲存正在編輯的軌道。重啟後，用滑鼠左鍵或右鍵切換倍率或關閉，不必再次重啟。

2× 在相鄰的渲染影格之間最多插入一幀。Multi Frame Generation 的 3×、4×、5×、6× 分別最多插入二、三、四、五幀。所有倍率都會啟用 Reflex。載入 Streamline 後選單會依支援程度限制倍率。若原先設定超過裝置上限，會顯示 `Limited to` 並使用可用的最高倍率，原設定保留到手動更改。可以和 DLSS Quality、DLAA 或 DLSS Off 搭配。DLSS Off 時仍使用原本的 Render Scale。開啟影格生成時 Vulkan 會停用垂直同步，可能看到畫面撕裂。Max FPS、F3 和效能報告的幀率都是遊戲渲染速度，額外的影格不會加快遊戲邏輯。

標題、載入、選單、Freeze Time 和 Classic 不補幀，切回遊戲會恢復。視窗沒有焦點時驅動也可能暫停補幀。右欄 `Ready` 表示可用，`3.9x paused` 表示已暫停，上一段遊戲的呈現幀數約為渲染幀數的 3.9 倍。若顯示缺少元件、硬體不支援或要求更新驅動，遊戲會沿用原本渲染。列車、動物、植被與海中生物會提供自身的運動向量。水波、透明特效、反射與剛露出的背景仍可能有殘影。本版使用固定倍率。
