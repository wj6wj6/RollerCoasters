# RollerCoasters 使用手冊（User Manual）

這份手冊給第一次使用的人與評分助教：怎麼啟動、每個畫面在做什麼、怎麼編輯與存讀軌道、怎麼切換各種效果。
所有按鍵都是預設值，可以在 Esc →`Controls...` 改（見第 11 節）。更細的行為說明在 [README](../README.md)，技術細節在 [技術文件](tech-document.md)，評分項目與展示方式的對照在 [評分對照](grading-map.md)。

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
| `Play` | 列出世界：`Grand Tour Island`（島、海與 62 點的繞島軌道）、`Flat Island`（平坦草地，蓋自己的軌道）或 `Coaster Canyon`（軌道闖關遊戲，第 14 節）。選一個按 `Play Selected World`（或雙擊、Enter） |
| `Auto Ride` | 自動展示：沿 Grand Tour 跑一圈（約 3 分鐘），自動切換車頭與追車視角，跟著一顆小光走完一個故事，途中有巨龍、鯨魚、火山噴發、TNT 礦車與煙火（第 10 節） |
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
| F3 | 效能畫面：FPS、每幀 CPU／GPU 各階段時間 |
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

- Esc →`Video Settings`：最上面 `Graphics` 選預設檔（`Classic` 是課程框架的固定光源，`Low`／`Medium`／`High`／`Ultra`），下面細項：`Lighting`、`Shadows`、`Bloom`、`God Rays`、`SSAO`、`Water Reflections`、`Underwater`、`Block Reflections`、`Particles`、`Clouds`、`Render Scale`、`Headlight`、`Fullscreen`、`Renderer`、`Materials...`。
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

## 11. 自訂按鍵與其他

- 標題 `Mini Games...`→`Coaster Race`（雲霄飛車賽車）：按住空白鍵加速，橘色軌道放開累積渦輪，過了綠色拱門再按下去。`C` 坐進車裡，`R` 重來。五條賽道、一輪獎盃賽、三級電腦對手；兩人同玩時紅車按 `A`、藍車按 `L`。最佳時間與幽靈車存在 `data\race.txt`。
- Esc →`Controls...`：照方塊遊戲 Key Binds，每個指令有主要與第二個按鍵，衝突顯示紅字；設定存在 `data\keybinds.txt`。
- 設定（畫質、Renderer）存在 `data\options.txt`，下次沿用。

## 12. 常用命令列參數

接在執行檔後面，方便直接進到要展示的畫面：

| 參數 | 作用 |
|---|---|
| `--renderer opengl\|vulkan` | 繪圖後端 |
| `--camera world\|train\|chase\|top\|fly` | 起始相機 |
| `--track <file>` | 載入軌道檔 |
| `--scenery on\|off` | 方塊島或平坦草地島 |
| `--trial <1-6>`、`--trial <1-6>:solved` | 直接進闖關的某一關：一開始的草稿，或能過關的軌道；加 `--trial-at <秒>` 看發車後第幾秒 |
| `--trial rush`、`shoot`、`photo`、`race`、`park`、`beat`、`escape`、`stop`、`quest`、`survive`、`smash`、`guard`、`snake`、`twist`、`dispatch`、`mine` | 直接進小遊戲（Track Rush、射靶、拍照、賽車、樂園、節奏、岔路逃亡、準點停車、追龍闖關、火車倖存者、撞城堡、守夜保衛車站、貪吃火車、接軌道拼圖、火車調度員、挖礦列車）；加 `--trial-at <秒>` 由程式自己玩那麼久。`quest:<1-5>` 直接坐追龍闖關的那一段，`race:<1-9>` 選賽車的賽道（1 到 5）、`My Track`（6）、第一個畫面（7）、兩人同玩（8）或頒獎台（9） |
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

## 13. 疑難排解

| 狀況 | 處理 |
|---|---|
| 畫面一片黑或閃退 | 改用 `--renderer opengl`；更新顯示卡驅動 |
| 進世界很慢 | 用 Release 版；第一次生成後會存檔，下次就快 |
| 世界看起來是舊的 | 刪掉 `data\saves\` 強制重新生成 |
| 中文輸入法擋住 W/A/S/D | 不會：程式依實體按鍵位置讀取，也會關掉輸入法 |
| 軌道檔讀不進來 | 畫面會顯示原因（點數不合法、某行缺 x y z），目前軌道保留 |

## 14. Coaster Canyon（軌道闖關）

`Play`→`Coaster Canyon`→選一關。每一關是兩座車站之間的一段軌道，一開始的草稿會撞上岩壁；把它鋪成列車真的過得去的樣子，再按 Enter 試車。列車離站後只靠重力，坡、彎、谷底都照物理算。

| 動作 | 操作 |
|---|---|
| 移動軌道 | 點黃色的控制點，拖箭頭或按 `G`（和第 6 節的編輯相同）。車站的點不能動 |
| 新增、刪除點 | `7`、`8`；每一關有點數上限（右上角 `Points`） |
| 試車／回來改 | Enter 或 `P` |
| 重來 | `Start over` 回到一開始的草稿（`Ctrl+Z` 可復原） |
| 換關 | Esc →`Trials...` |

右上角是這一關的目標、提示、軌道長度與點數。軌道變紅表示那裡有岩石。試車後，軌道上的顏色是每一處的速度（藍慢紅快），紅點是失敗的地方。

| 結果 | 原因 | 怎麼改 |
|---|---|---|
| `TOO SLOW: ROLLED BACK` | 速度不夠爬上坡 | 坡降低，或之前先多下降一點 |
| `FLEW OFF THE CREST` | 坡頂太尖、太快（輕於 -0.6 g） | 坡頂放圓，或再高一點讓它慢下來 |
| `CRUSHED IN THE DIP` | 谷底太急（超過 4.5 g） | 谷底放平緩 |
| `TIPPED OVER IN THE BEND` | 彎太急（側向超過 2.2 g） | 彎放大，或在高處、速度慢時轉彎 |
| `HIT THE ROCK` | 撞到岩壁 | 繞過、越過或從洞穿過 |

三顆星：列車到站、軌道長度不超過標準、收齊水晶。可以分幾次拿。六關都過了就開放 `Grand Opening`，從頭到尾跑一圈自己鋪的軌道。進度存在 `data\trials.txt`。

## 15. My Theme Park（蓋自己的雲霄飛車樂園）

`Play`→`My Theme Park`。一開始只有一座小車站、一段上坡和一圈空軌道。用零件把它變刺激，客人坐了付錢，再買更多，直到五顆星。

第一次進去會先看到目標，按 `Start building` 開始。接著畫面下方的黃框一步一步帶你做四件事：蓋一座小山、自己坐一次、升到兩顆星、蓋一個迴圈。該按的地方有黃框和箭頭；四步做完就自由發揮。

| 動作 | 操作 |
|---|---|
| 蓋軌道零件 | 右邊選一個，點軌道上綠色的地方（黃色表示那裡已經有零件，會被換掉）。蓋之前會先看到樣子，下方顯示刺激度會從多少變多少 |
| 拆掉零件 | `Take a part out`，再點那個零件；錢全部退回 |
| 加高、加長、加車廂 | 點了就買。上坡越高車越快，慢車過不了大迴圈 |
| 放風景 | `Park` 分頁選樹、花、燈、攤位、噴泉、摩天輪，點地面；放在軌道旁會更刺激。右鍵結束 |
| 自己坐 | 空白鍵或 `Ride it!`。滑鼠轉頭，左鍵射氣球賺金幣，再按空白鍵下車 |
| 讓時間快一點 | `F`：1、2、4 倍 |
| 轉動視角 | 拖曳空地，滾輪縮放 |

左上角的 `Thrill` 是刺激度（滑鼠移過去看最高速、倒轉次數、離座秒數、風景）；四步做完後，下面會出現有獎金的任務。畫面上方寫著下一顆星要多少客人（`Guests`）和多少刺激度（`Thrill`），達到的變綠色；升星會開放新的零件。五顆星時入夜放煙火，12 分鐘內是金牌、20 分鐘內是銀牌，之後可以繼續蓋。

樂園自動存在 `data\park.txt`。`Park` 分頁的 `Start a new park` 點兩下重新開始。
