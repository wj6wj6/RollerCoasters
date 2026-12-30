# 啟動、選單、快捷欄與展示

## 有什麼

- 啟動時先出現標題畫面：方塊字的 `RollerCoasters`、`Play`、`Tech Showcase`、`Load Track...`、`Options...`（Ride、Camera、Lighting、World 設定）、`Quit`，左下角版本。`Play` 打開 `Select World`：`Grand Tour Island` 與 `Flat Island` 兩列（小圖、名稱、說明、是否已有存檔），點選有白框，雙擊、Enter 或 `Play Selected World` 進入，`Cancel`／Esc 回標題。像方塊遊戲，標題與 `Play` 之前的畫面不載入世界，背景是深色泥土；進入世界時才從存檔讀入（沒有存檔就生成）並顯示載入畫面，`Quit to Title` 後放掉整個世界，`Scenery` 切換時放掉另一個島，記憶體只留正在玩的世界（F3 的 `Mem` 看得到下降）。自動化模式（`--screenshot`、`--doctor` 等）不顯示標題畫面。
- Windows 上從檔案總管點兩下只出現遊戲視窗，沒有終端；從終端執行時（例如 `--version`、`--doctor`）文字印在那個終端。
- 世界沒建好就進入會出現載入畫面（深色泥土背景、階段文字、綠色進度條）；生成好的世界存在 exe 旁的 `data\saves\*.world`，下次啟動直接讀檔。
- 選 `Grand Tour Island` 進入 `Grand Tour` 展示：`Train` 相機、`Run` 沒有開、列車停在上岸處。
- 全畫面場景，GLFW 視窗；左上角按鍵提示（Esc、`P`、`T`、`[ ]`、`1-9`、F1），下方九格快捷欄（`1`–`5` 相機、`6` Edit、`7` 新增點、`8` 刪除點、`9` Run），快捷欄上方是狀態列與剛選的格子名稱。
- F3 切換效能畫面（見 [performance.md](performance.md)），開著時取代左上角按鍵提示；F1 連它一起隱藏。
- F11 切換全螢幕（視窗所在的螢幕、原生解析度），再按一次回到原本的視窗位置與大小（原本最大化的話仍最大化）；`Lighting` 有同一個 `Fullscreen` 開關。
- Esc 選單：`Back to Ride`、`Ride`、`Camera`、`Track`、`Lighting`、`World`、`Grand Tour`、`Tech Showcase`（見 [showcase.md](showcase.md)）、`Quit to Title`；子畫面各有 `Done`，Esc 回上一層。
- Renderer（Vulkan 搬遷步驟 2，[ADR 0022](../../../../../docs/adr/0022-vulkan-alongside-opengl.md)）：`Lighting` 的 `Renderer: OpenGL / Vulkan` 像方塊遊戲的畫面設定，選了立刻存進 exe 旁的 `data\options.txt`（`renderer:vulkan`），選的和這次在畫的不同時問 `Restart now to draw with Vulkan?`（或 `... with OpenGL?`），Yes 關掉並重開程式，No 則下次啟動生效（旁邊顯示 `Next start`；Vulkan 在畫時顯示 `The default`（步驟 10f 時是 `No editing yet`，10g–10n 是 `A few effects later`），OpenGL 時 `Draws everything`）。沒有 `data\options.txt` 時預設 Vulkan（步驟 10 結束時改的）。步驟 10f 起 Vulkan 畫的是遊戲本身（見下面「遊戲用 Vulkan 畫」）；步驟 2–10e 時是 Vulkan 預覽：另一個視窗（沒有 OpenGL），把畫面清成天空色、48 秒過一天，上面用 Vulkan 畫方塊遊戲風的設定畫面（步驟 4）：左上角四行數字，下方按鈕 `Frames in Flight: 1/2/3`、`VSync: ON/OFF`、`CPU Work 8 ms: ON/OFF`、`GPU Work: 0/4/8/16 ms`、`Back to OpenGL`，滑鼠移上去變色、按下和對應按鍵效果相同，F1 隱藏與顯示。
- 預覽的標題也顯示時刻、fps、幾幀在跑與 vsync、CPU 假負載、GPU 時間、CPU 等 fence／acquire 的毫秒數、顯卡與按鍵提示；`1`／`2`／`3` 切幾幀同時在跑，`C` 讓 CPU 每幀在等完 fence 之後忙 8 ms，`G` 讓 GPU 每幀約忙 0／4／8／16 ms（標題 `gpu X ms (work Y ms)`），`V` 切 vsync（關掉時標題顯示 `MAILBOX` 或 `IMMEDIATE`）；Esc 在同一次執行改開 OpenGL 並把設定改回 OpenGL，關掉視窗則結束程式、設定保留。Vulkan 開不起來時也改開 OpenGL，標題畫面先顯示 `Renderer` 通知與原因。命令列 `--renderer opengl|vulkan` 優先於存檔；自動模式沒給 `--renderer` 時一律 OpenGL。
- 方塊島（步驟 5）：預覽一開先在畫面中間顯示 `Building the island NN%`，建好後介面下面是整座島（方塊與植物，像 Lighting 關掉時的燈光；還沒有水、玻璃、太陽與陰影，海的地方是天空色），相機像方塊遊戲標題畫面一樣慢慢繞著島轉，左上角多一行 `island: N of M chunks, D draws, X MB of vertices`。`--doctor` 多一項 `vulkan island`（畫了幾個分塊、幾次 draw call），它的 60 幀從島建好才開始算。
- 軌道與列車（步驟 6）：預覽一開就有 Grand Tour 的軌道（木枕木、鐵軌），列車（熔爐車與載著乘客的礦車）從上岸處出發、以程式裡 Grand Tour 的速度繞行，乘客會隨轉彎與上下坡擺動；`T` 或 `Camera` 按鈕切到跟車鏡頭（前車上方往前看），再按回繞島；`R` 或 `Ride` 隱藏／顯示軌道與列車；左上角多一行 `ride: shown, D draws (N train parts), X of Y along`。`--doctor` 多一項 `vulkan ride`（軌道 2 次 draw call、列車幾個部件）。
- 太陽光與陰影（步驟 7）：預覽預設 `Lighting: Sun`，方塊、軌道與列車逐像素被太陽（夜裡是月亮）照亮，有方塊、軌道與列車的影子，遠處漸漸沒入地平線的霧色；時間流動時影子跟著轉；`L` 或 `Lighting` 按鈕切回 `Basic`（步驟 5、6 的三盞固定燈光，沒有影子），`P` 或 `Time Passes` 停住時間；左上角多一行 `sun: N shadow maps, D draws in them, gpu X ms, the far one drawn K times`（X 是畫陰影圖的 GPU 時間，量不到時顯示 `gpu ?`；時間停住時 K 不再增加，但列車在遠處跑、影子超出細圖時粗圖仍跟著重畫，按 `R` 藏起軌道與列車才停）。`--doctor` 多一項 `vulkan sun`。
- 天空與海面（步驟 8a）：預覽預設 `Water: ON`（要 `Lighting: Sun`），島周圍是海：遠處的天空有雲、海面倒映島與天空、近處看得到水下、岸邊淺水與浪花，整個畫面經過 HDR 色調映射；`W` 或 `Water` 按鈕關掉海（回到步驟 7 的畫面），`Back to OpenGL` 在 `Water` 右邊；左上角多一行 `sea: N quads, D draws in its reflection and scene (HDR), with the shadow maps gpu X ms`（X 是畫面之前那批的 GPU 時間：陰影圖加海的離屏圖；開海時 `sun:` 那行就不再顯示 gpu），Lighting 是 Basic 時顯示 `water: off (needs Lighting: Sun)`。`--doctor` 多一項 `vulkan sea`。
- 海浪的另外兩種（步驟 8b）：`N` 或 `Waves` 按鈕（在 `Water` 下面）依序切 `Gerstner` → `Height Map` → `Wave Equation` → `Blend`，和程式的 World > Waves 一樣（預覽仍從 `Gerstner` 開始）；`Height Map` 是高度圖序列疊三層的海面，`Wave Equation` 起初是平靜海面，按 `B`（滑鼠指著的海面）或 `Drop a Stone` 按鈕（畫面中間）丟石頭後出現一圈圈往外擴的漣漪（compute shader 算的）。左上角多一行 `waves: ...`（波動方程時是 `N steps, P compute passes in the last frame`）。`--renderer vulkan --waves equation` 直接從波動方程開始。`--doctor` 多一項 `vulkan waves`（高度圖從哪裡來、波動方程走了幾步）。
- 海床與海中生物（步驟 8c）：開海時也建海床，畫面中間先顯示 `Building the sea floor N%`，建好後繞島的相機看得到島周圍一層層的淺灘、礁石與拱門，跟車鏡頭在水下的路段看得到海草、珊瑚、魚群、水母。左上角多一行 `sea floor: N of M chunks, D draws; sea life: B boxes in one draw`（B 約 6000）。`W` 關海時海床與魚也不畫。`--doctor` 多一項 `vulkan sea floor`。
- 水下的後製（步驟 8d）：跟車鏡頭在水下的路段，遠處沒入藍綠色的霧（紅色先消失），水面往下斜斜的光柱會晃動，漂浮的微粒與往上冒的氣泡；左上角 sea 那一行變成 `sea: N quads, D draws (HDR); under the water P passes, M specks and bubbles; shadow maps gpu X ms`（2360 寬的視窗也放得下）（P 是 6：光柱圖兩張、光柱、模糊兩次、霧）。`--doctor` 繞島的相機不到水下，沒有新項目；水下由 `SeaParityCheck` 對照 OpenGL。
- 陸上的水與雨（步驟 8e）：繞島時島上的池塘、小溪、瀑布是和海一樣的水（看得到後面的景物、有反光、表面微微起伏），不再是空的；左上角多一行 `water on land: N draws`（N > 0，下雨時加 `, raining`）。`K` 或 `Rain` 按鈕（在 `Water` 右邊；`Back to OpenGL` 移到最下面一列右邊）兩秒內下起雨，海面與池塘出現雨滴打出的小圈；`Wave Equation` 時雨滴與列車經過海水的水花丟進網格，`waves:` 那一行的 `N drops` 會增加。`--renderer vulkan --rain on` 一開始就下雨。`--doctor` 多一項 `vulkan land water`，`vulkan waves` 多 `N drops (the rain, the train)`。
- 泛光、god rays、夜海微光（步驟 9a）：繞島時太陽、海面的反光與夜裡的燈周圍有柔和的光暈，太陽在畫面裡、被樹或島擋住一部分時有光束；`O` 或最下面一列左邊的 `Bloom` 開關關掉後光暈與光束消失。左上角多一行 `after the scene: bloom 7 passes (+ god rays), night glow N`（N 只在夜裡、相機在水面上時是 5）。`--doctor` 多一項 `vulkan bloom`。
- SSAO 與濕地面（步驟 9b）：方塊之間的角落、樹下與草叢根部比較暗；`A` 或 `SSAO` 開關（最下面第二列右邊）關掉後變平。`K` 下雨後地面在幾秒內變濕：草地與石頭映出天空與景物、低處積水、雨滴在水窪打出小圈。`W` 關海但 Bloom 或 SSAO 開時，畫面仍有泛光與 SSAO（沒有海）。左上角 `after the scene:` 那行多 `SSAO 4 passes`（濕時 `, wet ground`）。`--doctor` 多一項 `vulkan ssao`。
- 雨絲與玻璃（步驟 9c）：`K` 下雨後鏡頭周圍有淡淡的斜雨絲（水下與俯視沒有）；島上的玻璃窗與溫室是半透明的，看得到後面的東西，海面倒影裡的玻璃與池塘也是半透明的。`water on land:` 那行多 `glass N draws; rain N streaks`。
- 頭燈與木棧橋（步驟 10a）：軌道懸空的地方站在木棧橋上（柱子、橫樑、燈籠、藤蔓），和 OpenGL 同一段路一樣；夜裡列車前方被頭燈照出一圈光。`--doctor` 多一項 `vulkan trestles`。
- 會動的景物（步驟 10b）：風車的扇葉在轉、羊豬牛在草地上走、三顆熱氣球上下飄、櫻花林有花瓣落下，和 OpenGL 一樣；`--doctor` 多一項 `vulkan moving scenery`。
- 特殊材質（步驟 10c）：鋼軌與礦車的金屬反光、金塊、鑽石與水晶的閃光、冰的鏡面，映出天空，和 OpenGL 的 Video Settings > Materials 設為 Sky 時一樣；步驟 10d 起照 TrainView 的預設 Screen，有海的圖（Water、Bloom 或 SSAO 開）時另外在畫面上追蹤，軌道映出旁邊的島、海與列車。互動時讀 `data/materials.txt`。`--doctor` 多一項 `vulkan materials`（10d 起也要求追蹤 pass 畫了）。
- `--renderer vulkan --doctor`：印出 Vulkan loader 版本、validation layer 是否安裝、每張顯卡（種類、Vulkan 版本、記憶體、驅動）與 `<- chosen`，再開預覽畫 60 幀（中途縮小一次），回報 `vulkan`、`vulkan window`、`vulkan resize`、`vulkan frames in flight`（CPU 與 GPU 各約 6 ms 負載、關 vsync，各畫 120 幀取後半，1 幀與 2 幀在跑各自的 fps，只是量測、不會失敗；2 幀應明顯較高）、`vulkan validation`（含量測那幾次；沒裝 layer 時註明未檢查）；全部通過結束碼 0。步驟 10f 起 `--renderer vulkan` 也可以配 `--screenshot`／`--benchmark`（之前被拒絕）。validation layer 只在 `--doctor`、`--screenshot` 與檢查程式開；遊玩與 `--benchmark` 不開（[ADR 0033](../../../../../docs/adr/0033-linux-build.md)），要開就設 `ROLLERCOASTERS_VULKAN_VALIDATION=1`。
- 遊戲用 Vulkan 畫（步驟 10f）：Renderer 選 Vulkan 重開後是同一個遊戲視窗：標題畫面、`Play` 選島、載入畫面、選單、快捷欄、五種相機、`Run`、軌道載入與存檔都和 OpenGL 一樣，只是由 Vulkan 畫（F3 的顯卡行寫 `<顯卡> / Vulkan`）。步驟 10g 起也能編輯（控制點、移動把手、點選、新增點、Track > Samples、Fly 的準心與建造，見 [editing.md](editing.md)）。步驟 10h 起也有 Lighting 關時 Fly 的綠色地平線、平坦島上軌道與列車的平面陰影（Shadows 開、不是 Top）、隧道裡每節車變暗的天光，標題與載入畫面是和 OpenGL 一樣的暗泥土方塊（由介面畫，兩邊相同）。還沒有的：F3 的 GPU 時間、材質包。Chase 相機進隧道會壓低、拖曳環繞不穿進方塊，和 OpenGL 一樣。Vulkan 開不起來時改開 OpenGL，標題畫面說明原因（Options > Lighting 也顯示 OpenGL）；畫到一半出錯或世界放不上顯卡就關窗、跳訊息，下次用 OpenGL。
- `Reset Track`（選單 `Track`）切到平坦草地島、顯示控制點、World 相機；`Grand Tour` 回到展示。

## 怎麼到達

開啟程式即可；按 Esc 打開選單，`Reset Track` 在 `Track`，`Grand Tour` 在主選單與 `World`。

## 怎麼用 CLI 驅動

- 成功：`smoke -Only tour`（預設展示的 Train 畫面）。輸出的 `world` 行是場景出現所花的秒數，可以拿來比較第一次生成與讀檔。
- 空狀態：`smoke -Only world-flat`（`--scenery off`，接近 `Reset` 後的畫面）。
- 視窗大小：`screenshot -Name narrow -AppArgs '--size','800x600'`。
- Vulkan：直接執行 `RollerCoasters --renderer vulkan --doctor`（不經 `control-app.ps1`，沒有截圖）。
- Vulkan 畫的遊戲（步驟 10f）：`screenshot -Name vk-tour -AppArgs '--renderer','vulkan'`，與不帶 `--renderer` 的同名截圖並排比；`--scenery off`、`--light off`、`--camera world|chase|top` 各一張。
- 快捷欄與 `Run`、`Reset Track` 沒有 CLI，需要手動檢查；自動模式（`--doctor`、`--screenshot`、`--benchmark`，包含 `smoke`）不畫快捷欄與按鍵提示，且維持隱藏視窗於背景繪製、不搶工作視窗焦點（`control-app.ps1 start` 與一般互動啟動仍正常顯示並聚焦）。
- Linux（`control-app.ps1` 只在 Windows）：`out/build/linux-app/Release/RollerCoasters --doctor`、`--renderer vulkan --doctor` 與 `--screenshot <檔>.png [--renderer vulkan]` 直接執行；沒有螢幕時前面加 `xvfb-run -a`（Mesa 的 llvmpipe／lavapipe，很慢但畫得出來）。CI 的 `linux-app` 每個 PR 都跑這三樣並上傳截圖。
- 選單畫面的排版：`screenshot -Name menu-track -AppArgs '--menu','track'`（`pause`、`ride`、`camera`、`track`、`video`、`video-light`、`video-water`、`video-scaling`、`video-rays`、`materials`、`world`、`controls`），在場景上打開該畫面再截圖；自動模式不收輸入，按鈕只能看、不能點。

## 容易騙過檢查的假象

- 截圖不含快捷欄與按鍵提示；選單只有 `--menu` 打開的那一頁，滑鼠停留的亮框與點擊效果只能手動看。
- 載入畫面也是「畫出東西」的畫面：泥土背景加進度條會通過 `frame` 檢查。所以 `--screenshot` 只計算載入完成後的幀；`world` 行的秒數若接近 0，表示讀到了存檔。
- 讀檔與重新生成走不同的路徑。要測生成，先刪掉 `data\saves\`（或重新建置 `LandTerrain.cpp`），否則測到的只是讀檔。
- 場景出現後的第一幀，貼圖可能還沒全部換好，所以預設畫 5 幀。

## 手動檢查

- 啟動後視窗立刻出現深色泥土背景的載入畫面（`Generating terrain` → `Building terrain`，綠色進度條持續前進），不會停在白色或沒有回應的視窗；載入期間可拖動、縮放視窗；記錄 Debug 與 Release 各自到出現場景的秒數。
- `Play Selected World`（Vulkan 與 OpenGL 各一次，`Scenery` 開與關）：按下後立刻是載入畫面，進度條一路前進、視窗可拖動，條走完後世界直接出現，前後都沒有停住；載入中關閉視窗，程式正常結束。第一次執行（驅動程式還沒有 shader 快取）最容易看出停頓。
- 關閉後再開一次：載入畫面顯示 `Loading world`，比第一次快很多，exe 旁出現 `data\saves\island.world` 與 `ocean.world`；修改並重新建置 `LandTerrain.cpp`（或 `buildStamps()` 列出的其他檔）後再開，會重新生成；刪掉 `data\saves\` 也會重新生成。
- 載入完成後關閉 `Scenery` 會短暫顯示平坦島的載入畫面，再開啟時立刻回到原島（不重新生成）。
- 正常啟動先出現標題畫面，`Play` → `Grand Tour Island` 後進入展示：`Train` 相機、`Run` 沒有開、列車停在原地，按 `Run` 才開始行駛；按 `Reset` 後看得到平坦島、軌道與控制點。
- 左上角提示與快捷欄清楚可讀；縮放視窗、最大化或在高 DPI 螢幕上，介面以整數倍放大、文字不模糊不被裁切；F1 隱藏與顯示。
- `RollerCoasters --renderer vulkan --doctor`：雙顯卡筆電列出兩張卡（獨顯 `discrete`、內顯 `integrated`），`<- chosen` 在獨顯；Vulkan 版本都在 1.3 以上；九項 vulkan 檢查 PASS（`vulkan`、`vulkan window`、`vulkan resize`、`vulkan frames in flight`、`vulkan island`、`vulkan ride`、`vulkan sun`、`vulkan sea`、`vulkan validation`）；記錄是否顯示 validation layer 已安裝。
- Renderer 切換：`Lighting` 選 `Vulkan (Preview)` → Yes：程式重開成預覽視窗，天空色隨時間變（白天藍、傍晚橘、夜晚深藍），標題 fps 約等於螢幕更新率；拖動縮放、最大化、最小化再還原都不當掉、不出現黑邊；Esc 回到 OpenGL 標題畫面，`Lighting` 顯示 `Renderer: OpenGL`，再關掉重開仍是 OpenGL。選 Vulkan 後按 No：這次照常玩，關掉再開才是預覽。
- Vulkan 介面（步驟 4）：預覽的字與按鈕和 OpenGL 選單一樣清楚（像素字型不糊、按鈕邊框完整），縮放視窗後按鈕跟著置中、GUI 倍率跟著變；滑鼠移到按鈕上變色，點 `VSync` 標題的 vsync 狀態跟著變，點 `Back to OpenGL` 回到 OpenGL；F1 隱藏後 fps 不應明顯變化。OpenGL 這邊的選單、快捷欄、載入畫面、F3 效能畫面看起來和改之前一樣（介面改成 vertex buffer + shader 畫）。
- Vulkan 方塊島（步驟 5）：預覽建島時進度數字往上跳、視窗可拖動不卡；建好後島的顏色與明暗和 OpenGL 版（Lighting 關掉、白天）相近，近的方塊擋住遠的（沒有穿透或閃爍），草與花的透明部分沒有黑框，遠處貼圖不閃（mip）；轉一圈 fps 穩定，`1`／`2`／`3` 切幀數不當掉；`--renderer vulkan --doctor` 的 `vulkan island` 與 `vulkan validation` PASS。OpenGL 這邊 Lighting 關掉時島看起來和改之前一樣（方塊改用 shader 畫）。
- Vulkan 軌道與列車（步驟 6）：軌道和列車的顏色、明暗、貼圖和 OpenGL 版（Lighting 關掉）相近；列車沿軌道平順前進、不抖、不穿過軌道，乘客的頭和手臂接在身上（矩陣算對），外層皮膚的透明處沒有黑塊；跟車鏡頭看到軌道往前延伸；`T`、`R` 切換不當掉；`--renderer vulkan --doctor` 的 `vulkan ride` 與 `vulkan validation` PASS。OpenGL 這邊列車看起來和改之前一樣（部件矩陣改成自己算）。
- Vulkan 太陽光與陰影（步驟 7）：和 OpenGL 版 Lighting 開（雨、水、頭燈關掉）的明暗、影子位置與軟邊相近；葉子的影子有洞，列車的影子跟著列車跑；鏡頭附近（細圖）與遠處（粗圖）的影子交界看不出線；`L`、`P` 切換不當掉；`vulkan sun` 與 `vulkan validation` PASS。OpenGL 這邊 Lighting 開的畫面和改之前一樣（算式搬到 `SunLight`）。
- Vulkan 天空與海面（步驟 8a）：和 OpenGL 版 Water 開、Lighting 開（雨關掉、平靜海面）的天空、海色、倒影與岸邊浪花相近；雲是柔和的團塊，在 NVIDIA 上也不是斜斜的方塊（雜湊不用 sin）；倒影上下對齊島（沒有上下顛倒或偏移）、海面下看得到淺處的沙與石頭、遠處海與天空的交界沒有縫；縮放視窗、最小化再還原、`W`／`L` 來回切都不當掉、畫面不黑；`--renderer vulkan --doctor` 的 `vulkan sea` 與 `vulkan validation` PASS。OpenGL 這邊 Water 開時海面看起來和改之前一樣（海的 GLSL 與算式搬到 `SeaGlsl`、`SeaPlan`）。
- Vulkan 海浪（步驟 8b）：`Height Map` 的海面紋路、速度與 OpenGL 版同一個模式相近；`Wave Equation` 丟石頭後漣漪是圓的、往外擴、慢慢變小，鏡頭轉動時漣漪留在世界裡原地（網格整格跟著鏡頭走）；三種來回切、切到 `Wave Equation` 時從平靜海面開始；Frames in Flight 1／2／3 都不閃、不當掉；`vulkan waves` 與 `vulkan validation` PASS。OpenGL 這邊三種海浪看起來和改之前一樣（排程搬到 `WaterWaves::GridSchedule`、細網格搬到 `SeaPlan::fineSurface`）。
- Vulkan 海床（步驟 8c）：繞島時看得到島周圍的淺灘與礁石，和 OpenGL 開 Water 時從上面看的一樣；跟車鏡頭在水下路段看得到珊瑚、海草、魚群（魚頭朝游的方向、尾巴擺動）、水母；`vulkan sea floor` 與 `vulkan validation` PASS。OpenGL 這邊海床與魚看起來和改之前一樣（海床改吃 `OceanWorld::takePacked` 的資料，魚改成 `seaLife()` 的方塊清單）。
- Vulkan 水下（步驟 8d）：跟車鏡頭進水後，霧色、光柱的位置與晃動、氣泡與 OpenGL 版同一段路相近；從水下看海面（Snell 視窗、亮的太陽）沒有一塊塊不同的顏色；出入水面時不閃、不當掉；`vulkan validation` PASS。OpenGL 這邊雲、水下光柱、海床焦散的花紋換了一組（雜湊最後的 `fract()` 折回來，見 ADR 0022 步驟 8d），疏密與亮度和以前相近。
- Vulkan 陸上的水（步驟 8e）：瀑布、小溪、池塘和 OpenGL 開 Water 時看起來相近（瀑布是青綠的流水面、池面映著天空），水後面的海透得過來；開 `Rain` 時海面有雨滴圈，`Wave Equation` 時跟車經過海水的地方有一圈圈水花；`vulkan land water`、`vulkan waves`、`vulkan validation` PASS。OpenGL 這邊畫面不變（攪動網格的計算搬進 `WaterWaves::Stir`）。
- Vulkan 泛光與 god rays（步驟 9a）：和 OpenGL 開 Video Settings > Bloom 時看起來相近（傍晚對著太陽時樹的輪廓透出光束，強光邊緣有一圈霧霧的亮）；夜裡從海面往下看時，海床的發光物在水裡暈開；`vulkan bloom`、`vulkan validation` PASS。OpenGL 畫面不變。
- Vulkan SSAO 與濕地面（步驟 9b）：和 OpenGL 開 Video Settings > SSAO、World > Rain 時看起來相近（角落的陰暗、濕地面的反光與水窪）；SSAO 開開關關、Water 關、下雨停雨時不閃、不當掉；`vulkan ssao`、`vulkan validation` PASS。OpenGL 這邊雨滴圈的位置與時間換了一組（hash），SSAO 往右上挪了半個像素，其餘不變。
- Vulkan 雨絲與玻璃（步驟 9c）：和 OpenGL 開 World > Rain 時的雨絲相近；玻璃窗、倒影裡的玻璃與池塘和 OpenGL 一樣半透明；`vulkan waves`（含雨絲條數）、`vulkan land water`（含玻璃）、`vulkan validation` PASS。OpenGL 的畫面不變。
- Vulkan 頭燈與木棧橋（步驟 10a）：跟車鏡頭在夜裡（或隧道裡）時前方的光圈和 OpenGL 同一處相近；繞島時木棧橋的位置、高度、藤蔓與燈籠和 OpenGL 一樣，影子落在地上；`vulkan trestles`、`vulkan validation` PASS。OpenGL 畫面不變。
- Vulkan 會動的景物（步驟 10b）：繞島時看得到風車扇葉轉、動物走動、熱氣球飄、花瓣落下，海面倒影裡也有；`vulkan moving scenery` PASS。OpenGL 這邊風車與動物不再跟著樹葉隨風搖（舊的畫法意外繼承了最後一個植物頂點的擺動），其他畫面不變。
- Vulkan 特殊材質（步驟 10c）：跟車鏡頭與繞島時，鋼軌、礦車、金塊、冰的反光和 OpenGL（Video Settings > Materials 設 Sky）並排看相近；平坦島北邊（Reset Track 後往北看）的展示台八種材質各有自己的高光與反射；`vulkan materials`、`vulkan validation` PASS。OpenGL 這邊只有金、寶石的閃光換了位置（雜湊不用 `sin()`），其他畫面不變。
- Vulkan 螢幕空間材質反射（步驟 10d）：OpenGL 的 Video Settings > Materials 設 Screen（預設），Vulkan 預覽開 Water；跟車鏡頭看鋼軌與展示台，軌道與金屬映出的島、海、列車和 OpenGL 並排看相近，水面上沒有追蹤的痕跡；`vulkan materials` 說「reflections traced on screen」、`vulkan validation` PASS。OpenGL 這邊畫面不變。
- Vulkan 畫的遊戲（步驟 10f）：Video Settings > Renderer 選 Vulkan → Yes：程式重開，標題畫面、選單與快捷欄和 OpenGL 一樣清楚；`Play` 兩座島各進一次（載入畫面進度條前進、建好後和 OpenGL 同一個相機並排看相近），切五種相機、`Run`、Lighting 開關、Water／Bloom／SSAO、時間、`Quit to Title` 再 `Play`、F11 全螢幕、縮放視窗，都不閃退、不黑屏；F3 顯示 `/ Vulkan`；選單切回 OpenGL → Yes 回 OpenGL。
- Vulkan 不走後製時的水與玻璃（步驟 10e）：Vulkan 預覽關掉 Water、Bloom、SSAO（或 Lighting 設 Basic），看平坦島上的池塘與玻璃；陸上的水和玻璃要畫出來、透得到後面，和 OpenGL 並排看相近，玻璃不會蓋住後面的列車；`vulkan validation` PASS。
- 多幀在跑（步驟 3）：預覽裡按 `V` 關 vsync、`C` 開 CPU 負載、`G` 按到 8 ms（與 CPU 差不多），`1` 與 `2` 來回切：2 幀時 fps 明顯較高、標題的 fence 等待變小；開著 vsync 時兩者都停在螢幕更新率。`--doctor` 的 `vulkan frames in flight` 一行記錄兩個 fps。
- 按 `P` 列車開始與停止，提示行跟著變成 `Stop the train`／`Run the train`；`[`、`]` 每次改 0.5，停在 0 與 10。
- `1`–`5` 與點格子切換五種相機，選中的格子有白框，上方短暫顯示名稱；`6` 切換 Edit（格子變綠）；`7` 進入新增點；`8` 刪除選取的點；`9` 與 `P` 相同。
- Esc 打開選單時場景變暗、不再回應 WASD 或拖曳；每個子畫面的按鈕都做一次，確認效果與舊面板相同：`Ride`（Run、Arc Length、Speed、Step Back／Forward）、`Camera`（相機循環、FOV、Fly Speed）、`Track`（Spline 左鍵往後右鍵往前、Edit、Add／Delete、Undo／Redo 依歷史啟用、Load／Save、R±X／R±Z、X／Y／Z 微調、Reset Track）、`Lighting`（五個開關、Time 以 15 分鐘為單位）、`World`（Water、Rain、Scenery、Grand Tour、材質包清單、Open Pack Folder）。
- F11：在標題、選單、各相機（含 Fly 鎖定滑鼠時）都能切換全螢幕；全螢幕時場景與介面填滿整個螢幕、沒有拉伸，介面依新大小重新排版（GUI 縮放可能變大一級）；按住 F11 只切換一次；再按 F11 回到原本位置與大小。先最大化再切換，回來時仍是最大化，按還原鍵回到最大化前的大小。兩個螢幕時，把視窗拖到第二個螢幕再按 F11，全螢幕出現在第二個螢幕。`Lighting` 的 `Fullscreen` 開關與 F11 狀態一致。全螢幕時 Alt+Tab 切到別的視窗，遊戲不縮到工作列、留在後面，別的視窗正常顯示在它前面；點回來（或 Alt+Tab 回來）仍是全螢幕並蓋住工作列。兩個螢幕時點另一個螢幕，遊戲的螢幕照樣顯示。
- Windows 鍵（`Lock Windows Key` 開著時）：遊戲中（在世界裡、沒開選單）按左或右 Windows 鍵，開始功能表不出現、視窗不換到後面（視窗與全螢幕都是），Win+D、Win+Tab 也沒有作用；按 Esc 打開選單、在標題畫面或載入畫面時按 Windows 鍵照常打開開始功能表（全螢幕時遊戲留在後面，不縮小）。遊戲中按住 Windows 鍵再按 Esc 打開選單後放開，開始功能表不會跳出來；選單中按住 Windows 鍵、關掉選單後放開，系統不會以為 Windows 鍵一直按著。Alt+Tab 與 Ctrl+Alt+Del 永遠有效；切到別的程式後 Windows 鍵在那裡照常可用。飛行中一直按著 WASD、F3 開著、游進海底等畫面較忙時，Windows 鍵仍被鎖住（hook 在自己的執行緒）。全螢幕時讓開始功能表出現（選單中、或開關 OFF），畫面不會黑一下，遊戲留在開始功能表後面。
- Fly 相機鎖定滑鼠時按 Esc：滑鼠放開並打開選單；按 `G` 搬點、`R` 傾斜或放置新點時按 Esc 只取消該動作，不打開選單。
- 選單 `Quit to Title` 回到標題畫面（泥土背景，世界被放掉），再 `Play` 會重新載入（有存檔時數秒內），標題畫面的 `Quit` 與視窗的關閉鈕都會結束程序。
- 記憶體：進入島後 F3 記下 `Mem`；`Quit to Title` 再進同一個島，`Mem` 回到差不多的數字（不會每次多一份）；`World` 的 `Scenery` 關掉再打開，也不會兩個島同時留著。
- `Flat Island`：平坦草地、起始軌道、World 相機、Edit 開啟（與 `Reset Track` 相同）；改過軌道後 `Quit to Title` 再選 `Grand Tour Island`，自己的軌道仍在，只換成島的地形；選回 `Flat Island` 也一樣。
- 標題畫面按 Esc 不會離開；從標題的 `Options...` 進設定畫面，`Done`／Esc 回 `Options`，再回標題；從標題的 `Load Track...` 載入成功後直接進入世界，`Cancel` 回標題。
- 開著中文輸入法（注音）時，WASD、`P`、數字鍵與 Esc 都照常作用，不會跳出選字視窗。
- `Controls`（Esc 選單與標題的 `Options...` 都有）：
  - 群島遊玩中打開時，確認頁首註明清單屬於其他模式，並提示群島駕駛的 P、R、V、Home。回標題後仍顯示一般改鍵說明。
  - 清單依 `Interface`、`Hotbar`、`Ride and Cameras`、`Editing Points`、`Fly Camera` 分組，滾輪（含觸控板兩指）捲動，右側捲軸跟著動；預設沒有紅字，`Reset` 與 `Reset All` 是灰的。
  - 點 `Run / Stop` 的鍵，按鈕變成黃色 `> P <`；按 `K`：變成 `K`，`Reset` 可按，回到遊戲後 `K` 開停列車、`P` 不再有作用，左上角提示變成 `K  Run the train`。
  - 點 `Undo` 的鍵，先按住 Ctrl（顯示 `> Ctrl+... <`）再按 `U`：變成 `Ctrl+U`，Edit 開著時 Ctrl+U 復原、Ctrl+Z 不再復原。只按 Ctrl 再放開：變成 `Ctrl`。等待按鍵時按 Esc：變成 `None`，不會關掉畫面；點畫面其他地方：取消，保留原本的鍵。
  - 把 `Slot 1` 設成 `W`：`Slot 1` 與 Fly 的 `Forward` 都變紅字；`Look Ahead Again`（R）與 `Tilt Point`（R）不是紅字。`Reset All` 後全部回到預設。
  - 把 Fly `Forward` 改成 `I`：Fly 相機下 I 前進、W 不動；按住 Ctrl 時 I 仍會加速前進。把 `Fullscreen` 改成 `F10`：F10 切換全螢幕，F11 不再有作用；設定 `Fullscreen` 的鍵時按 F11 會被設成新鍵，不會切換全螢幕。
  - 清單下方 `Lock Windows Key: ON`（預設）：點一下變 `OFF`，回到遊戲按 Windows 鍵會打開開始功能表；再點回 `ON` 又鎖住。`Reset All` 不改變它；關掉程式再開保持上次的設定（`data\keybinds.txt` 的 `lockWindowsKey=` 行）。
  - 關掉程式再開：改過的鍵仍在（exe 旁 `data\keybinds.txt` 每個指令一行）；刪掉這個檔案再開，全部回到預設。
- 關閉視窗會結束程序。
- Linux（[ADR 0033](../../../../../docs/adr/0033-linux-build.md)），在實機（X11 或 Wayland 的 XWayland）上：
  - 標題畫面 → `Play` → 世界載入並出現場景；記錄發行版、桌面、顯示卡與驅動。`--renderer vulkan --doctor` 在雙顯卡筆電上 `<- chosen` 在獨顯；預設的 Vulkan 與 `--renderer opengl` 都能玩。
  - F11 蓋滿目前的螢幕（含面板），再按一次回到原本的大小與位置；全螢幕時 Alt+Tab 切走，遊戲不縮小。
  - Fly（快捷欄 5）點一下鎖住滑鼠，滑鼠轉向不會跑出視窗、游標不見；Esc 放開並打開選單。滾輪在 World 縮放、在 Fly 改速度。
  - 打開中文輸入法（注音）時在 Fly 按 W A S D 仍然移動，不會跳出選字窗。
  - `Controls` 沒有 `Lock Windows Key`；`Load Track` 的 `Open Folder` 用檔案管理員打開 `TrackFiles/`。
  - Video Settings 換 Renderer 後 `Restart Now`：程式關掉後自己再開一次。

## Cinematic Ride

用 `smoke -Only pace` 確認實際播放約 21.7 秒看到山羊、66.6 秒看到熊貓與鸚鵡、135.5 秒看見鯨魚、186.8 秒仍在放煙火。與舊的 `--tour-at` 演出座標分開。正常播放約 191 秒，上坡慢、下坡快，入水平順，觀賞區後不追趕。暫停再繼續時不跳幀，終點重播從靜止出發。

展示音效用實體喇叭或耳機驗收。Auto Ride 開始後應聽到柔和琴聲與輕柔連續的滾動聲。確認開場鋼琴分解和弦、火山左右交替的低音、珊瑚礁高音回應及海灣逐層加入的弦樂與節奏，留意撞拱與鯨鳴前的留白，確認暫停或跳轉後沒有殘響跳回開場。聽開場後 8～17 秒，不應每隔約半秒出現兩下敲擊聲。入水後滾動聲應變弱。M 關閉、再按恢復，暫停及最小化應停止發聲，恢復時接續畫面。確認左側 TNT 爆炸、巨龍由右往左掠過、入水、鯨鳴與煙火的時機。Esc 離開時不再播放。doctor、smoke 和 benchmark 不開啟音訊裝置。TourAudioCheck 離線比對重播、左右聲道及起訖邊界。用立體聲聽 Auto Ride 的海灣段，第一發在右側，118.49 與 118.62 秒的雙球由左到右，最後金球與白星應居中。手動換鏡保留自動運鏡的混音。

標題畫面展示列只有黃色 Auto Ride，寬度與 Play 相同，不顯示 Train 或 Chase。點 Auto Ride 啟動自動運鏡。冷啟動時確認首幀顯示後從靜止平順出發，載入時間不應算入演出。用 `smoke -Only demo-pause` 檢查選單。原版 Grand Tour 從 Chase 與 Train 分別按 Esc → Cinematic，兩者都應由車頭自動開始，演出座標 41 拉遠、45 回到車頭，F5 和 F6 仍可接手及恢復。兩個入口都能用數字 5 飛離列車，見 [cameras-and-input.md](cameras-and-input.md)。用 `smoke -Only show` 比較火山、石拱崩落、入水折射、巨鯨、隧道與海灣煙火，另以 `--tour-at 81.2 --renderer vulkan` 看遺跡上方的巨鯨。一般遊玩維持原本生物與光照。

以 Classic Faithful 32x 比對 OpenGL High 與 Vulkan High 的 `story-glow-*-64` 和 `story-glow-*-82.5`。開場後引路光沿軌道一側低飛，光核與彩帶不應遮住珊瑚、魚群和遠方軌道。確認深海重新點亮及最後化成星星仍清楚可見。

故事的光與字幕用 `smoke -Only story` 檢查，下方的字幕依 README 的表（`story-ember` 還在淡入，`story-back` 的字幕要再過一瞬間才出現）：`story-start` 光很小、`story-ember` 橘色光點從熔岩湖飛向光、`story-fear` 光縮小在車邊、`story-whale` 青色光點從巨鯨落下、`story-dark` 光熄成灰塊、`story-back` 收過的四種顏色爆開，晶石的紫色光點正飛向光、`story-home` 光仍在車前且煙火是它帶的顏色、`story-dragon` 黑龍在左側水面上閉嘴跟著光、`story-end` 白星在橘球中央且黑龍在左側天空。播放時按 F1 隱藏字幕、再按顯示，暫停時也有效。從演出時間 90 秒連續播放到 99 秒，確認約 94 秒熄燈時配樂變輕、仍聽得見鐘聲，約 95.8 秒平滑恢復原音量，每得到一種顏色的鐘聲比前一次多一個音。

手動看完整一圈，確認載入不偷跑、山頂減速、俯衝後視野復原、入水後光線仍亮、煙火在前方。P 暫停與續播，終點停車再按 P 重播，Esc 回普通模式。改一個控制點確認展示按鈕停用，Undo 後可用。

## NVIDIA DLSS

- 驗證跨幀同步時啟用 Khronos 驗證層、`ROLLERCOASTERS_VULKAN_VALIDATION=1` 和 `VK_LAYER_VALIDATE_SYNC=1`，跑 `smoke -Only light-rt-garden-dlss`。確認 `DLSS active`、沒有 `vkCmdFillBuffer` 的 `WRITE_AFTER_WRITE`，並檢查支架周圍的花與藤蔓隨風搖動時沒有局部黑斑。

- Windows x64、RTX、NGX、Vulkan 與 Shader 的組合下，進入世界，Esc → Video Settings → DLSS & Scaling 第一排左側選 DLSS。右邊確認輸入、輸出尺寸。依序選 Quality、DLAA、Off，切相機、縮放視窗、換世界。關閉時應回復先前的 Render Scale。
- `smoke -Only dlss` 的 `dlss-settings` 看選單，`dlss-quality` 與 `dlss-dlaa` 看同一段軌道，`dlss-invalid` 要結束碼 2 且沒有截圖。檢查成功日誌有 `DLSS active`。選單右欄應分別說明原因：沒有 SDK 的建置是 `Built without NGX SDK`，拿掉執行檔旁的 DLL 是 `nvngx_dlss.dll missing`，顯卡或驅動不支援是 `Needs RTX + driver`。改到 SDK 的尋找方式時，在沒有 `out/ngx` 的 git worktree 重新設定 CMake，確認仍找到主要 checkout 的 SDK。退回時畫面正常仍不代表有啟用。

## Frame Generation

先在有 Khronos 驗證層及 4× 硬體的 Windows 執行 `pwsh -File scripts/control-app.ps1 benchmark -Name fg-4x-validation`，取得焦點並保持到測試完成。Windows Streamline 版本的 `fgsync` 子目錄應含 DLL 與 JSON。前景補幀時確認 stderr 有 `FG sync` 和非零呈現次數。對照開關驗證層兩次結果，`initial layouts`、`transfer dependencies` 和 `buffer fills` 應大於零。再開啟三項光追重跑，檢查呈現 semaphore、Reflex 共用交換鏈（尤其是 vkLatencySleepNV 與 vkAcquireNextImageKHR 跨執行緒存取）、影像轉換、複製與填值均無驗證錯誤。

- Windows、RTX、Vulkan、Shader 和 Streamline。在 Video Settings → DLSS & Scaling 第二排從 Off 切到 2x 或更高倍率，確認詢問重開。選 No 不要立刻關窗，下次重開後保留設定。進入世界，確認按 Esc 暫停，回到遊戲後恢復，測試切換 DLSS、關閉 FG、F11、視窗縮放及回標題再進入。
- `smoke -Only fg` 包含 `fg-settings`、`fg-native`、`fg-quality`、`fg-multi`、`fg-multi-settings` 和 `fg-invalid`。檢查選單行高、文字、車軌與天空，非法倍數應回傳 2 且沒有截圖。缺 SDK、OpenGL 與 Classic 要保留正常畫面。
- 隱藏視窗有可能完全不補幀。照 operations 的前景 benchmark 步驟，必須確認 `Benchmark focus: yes`、`Frame Generation active` 且 presented / rendered 接近所選倍率。測試左右鍵循環及不同倍率暫停與恢復。檢查驗證層輸出及切換後的閃爍、重影與 UI 清晰度。

## 展示跳轉

- Classic Faithful 32x 執行 `smoke -Only seek`。OpenGL High、Vulkan High 對照 130.5、135.5、140.5 秒的海底畫面與 190.22 秒的尾聲。
- Auto Ride 與 Cinematic 中按 K 暫停，J 倒退 5 秒、L 前進 5 秒。跳轉後應仍暫停且無聲，再按 K 應由新位置恢復聲畫。播放中逐次按 J、L，長按不自動連跳。檢查 F5、F6、5 與 M 狀態保留，Fly 不應改變位置。
- 開頭 J 回到 0，快到終點 L 停在片尾。按 J、K 回看最後五秒，抵達片尾按 K 從頭重播。Play 不接管 J、K、L。

## 海灣片尾與煙火聲

- Classic Faithful 32x 執行 `smoke -Only show-curtain`。在 Vulkan High、OpenGL High 比對 120 的白星、121.25 的餘光與龍、122.8 的五色光點和 124 的暮色海灣。121.75 前海灣不壓暗，末句字幕先退場，五色光點先於片尾字樣亮起，重播提示不重疊。
- 從 `--tour-at 111 --director` 連續播放，聽火箭升空、短促爆開與不規則細碎聲，左右兩側煙火有方位，中央金球和白星在中央。到站前 0.8 秒輪軌與行車風聲漸弱，到站後列車不再繞行，尾音在四秒內淡出。P 暫停與恢復、M 靜音、F1 隱藏提示，片尾出現 Replay 時按 P 重播，Esc 回到 Play。
