# 光影、時間與天氣

## 煙火映光

以 Classic Faithful 32x 執行 `smoke -Only show-afterglow`，在 OpenGL 和 Vulkan High 比較 119.1、119.44、119.99 秒。金球與白星應短暫照亮岸邊和車體，結尾回復暮色。連續播放確認無全畫面白閃、月光與陰影方向不變。

## Auto Ride 海灣暮色

套 Classic Faithful 32x，執行 `smoke -Only story-sky` 比較 Vulkan 與 OpenGL High。104.8 秒出海時地平線有暖橙餘暉，112.3 秒海面轉紫，119.8 秒藍紫天空襯出煙火和龍的剪影。連續播放確認霧與反射同步漸變，回跳後顏色一致。另開一般模式，確認相同時刻仍保留原本夕陽。

## Auto Ride 小光

以 Classic Faithful 32x 執行 `smoke -Only story-glow`，比較 OpenGL High 與 Vulkan High。開場枕木呈暖色，巨鯨送色後轉青，深海熄滅時沒有殘光，破牆時短暫變亮。檢視海灣水面的高光隨視角與波浪移動。燈光只用於進階光照，範圍內不另外計算遮蔽，Classic 維持原樣。

## 有什麼

- `Video Settings`（[ADR 0032](../../../../../docs/adr/0032-video-settings-presets.md)）：`Graphics` 預設檔 `Classic`／`Low`／`Medium`／`High`（預設；只有內顯時第一次是 `Medium`），一次設好下面的細項；改了細項顯示 `Custom`，改回去恢復。細項：`Lighting`（`Shader`：shader 逐像素光照、跟著鏡頭的 shadow map；`Classic`：固定管線）、`Shadows`（`Off`／`Low`／`Medium`／`High`／`Ultra`，第 3 期；`Classic` 只有開關）、`Bloom`、`God Rays`（太陽光束，第 2 期從 Bloom 分出來，只有 `High` 開）、`SSAO`、`Block Reflections`（同 `Materials...` 的 `Reflections`），以及不受預設檔影響的 `Headlight`。`Classic` 用不到的細項變灰。全部存在 `data/options.txt`，重開沿用。
- `Video Settings` 的分頁：第一頁只有 `Graphics`、`Max FPS`、`Lighting`、`Fullscreen`、`Renderer`、`Style`，細項依用途在四個子頁：`Light & Shadows...`（Shadows、SSAO、Bloom、God Rays、Block Reflections、Headlight）、`Water & Sky...`（Water Reflections、Underwater、Particles、Clouds）、`DLSS & Scaling...`（DLSS、Frame Generation、Render Scale）、`Ray Tracing...`（四個光追開關），另有 `Materials...`。子頁按 `Done` 或 Esc 回第一頁。
- `Water`（海面波浪、反射與折射）在 `World`，不是畫質：Lighting 是 `Classic` 時也有海（海床加一層半透明的平面海，不畫魚）。`Shader` 時不管 Water、Bloom、SSAO 開哪些都有天空與色調映射。
- Lighting 是 `Classic` 時（固定管線）平坦島上的 `Shadows` 是把軌道與列車壓扁到地面的半透明黑影（平面陰影，Top 與大島不畫）；Fly 相機在島外看得到一片暗綠的地平線。兩者的數字與規則在 `ClassicFrame.h`，OpenGL 與 Vulkan 相同（步驟 10h）。
- `Time`（`World` 畫面，0–24 時）控制太陽、月亮與天空；光源白天像裝飾，夜晚與暗處才照亮四周。
- `Freeze Time`（`World` 畫面，或 `T`）：列車、海浪、雲、雨、動物與煙全部定格，相機照常移動；再按一次繼續。
- `Rain`：天空轉陰、雨絲、水面漣漪，地面逐漸變濕並出現會反光的水窪。
- `Materials`（`Video Settings` →`Materials...`）：特殊材質各有自己的反光：鋼軌與礦車是金屬、金塊與礦石裡的金點像黃金、水晶與鑽石有閃光與彩色火光、玻璃與冰有 Fresnel 反射（冰上還有一層水膜）、雪會閃爍、海晶石有隨角度變色的薄膜、熔岩的光可調。每種材質的 `Roughness`、`Metallic`、`Reflectance`、`Clear Coat`、`Sparkle`、`Iridescence`、`Emissive` 都有滑桿，存在 `data/materials.txt`；`Reflections` 可選 `Off`（只有太陽的高光）、`Sky`（只映天空）、`Screen`（預設，螢幕空間追蹤映出場景）。平坦編輯島北邊有一排展示台（金、鐵、鑽石、水晶、玻璃、冰、雪、岩漿），站在冰地板上。
- `Style`（`Video Settings` 的 `Renderer` 右邊，不受預設檔影響；`--style natural|toon|sketch|painterly`）：非寫實（NPR）畫風，在後製的最後一步、合成之後畫（只有 OpenGL 且 Lighting 是 `Shader`；以 Vulkan（預設）畫時按鈕變灰、顯示 `Style: OpenGL only`，要先把 `Renderer` 改成 OpenGL 並重開；Lighting 是 `Classic` 時也變灰）。`Toon` 是把光影（不是貼圖）分成柔和邊緣的四階色塊加描邊，夜晚也有分層、描邊較淡，方塊貼圖的細節保留；`Sketch` 是暖色紙上的鉛筆排線（越暗排線層數越多、角度不同）加描邊與淡淡的原色；`Painterly` 是 Kuwahara 濾鏡的油畫筆觸加畫布紋理與柔和輪廓。`Natural`（預設）與原本完全相同。
- `Reflect`（`World` 畫面第一列 `Water` 與 `Rain` 中間，`--reflect scene|sky`）：水面的光學。`Scene`（預設）是多 pass 的場景反射與折射：反射 pass（鏡射相機）、螢幕空間反射、水面下的場景與深度；`Sky` 只用天空環境貼圖（sky box）：反射與折射都只查天空（折射光線朝下時是 sky box 的暗藍底），不畫反射 pass、不做 SSR、不看水面下的場景。Renderer 選 Vulkan 時也一樣（不畫反射 pass、夜晚不做水下微光的副本）。用來對照 P4 的 Sky mapping 與 Multi-pass 兩種做法。`Sky` 優先於 Video Settings 的 `Water Reflections`：選 `Sky` 時不管哪一級都不畫反射 pass、不做 SSR；`Scene` 時照 `Water Reflections` 的級數（`Off` 只把反射換成天空，折射仍是水面下的場景）。
- `Waves`（`World` 畫面，或 `V`）：海面的 `Blend`（預設，下面三種合一：Gerstner 長浪、高度圖兩層細浪、波動方程的漣漪）、`Gerstner`、`Height Map`（課程高度圖序列三層疊加）、`Wave Equation`（GPU 解波動方程；`B`、Fly 關 `Edit` 時右鍵丟石頭，列車穿過海面、下雨都會激起漣漪）。

## 怎麼到達

選單（Esc）的 `Lighting`（其中的 `Materials...`）與 `World`。

## 怎麼用 CLI 驅動

- shader 路徑是否可用：`doctor`。`shader lighting` 或 `post effects` 出現 `FAIL` 時，其他截圖都不能當成光影的證據。
- 成功：`smoke -Only light`（`light-off`、`light-night`、`light-rain`，以及天空的 `light-sky-afternoon`、`light-sky-sunset`、`light-sky-dusk`、`light-sky-twilight`、`light-sky-night`、`light-sky-rain-night`，以及海面閃光的 `light-sea-glitter`）。
- 黃昏：`screenshot -Name dusk -AppArgs '--time','17.75','--camera','world'`。
- 高空俯瞰海面：`smoke -Only light-sky-aerial`（`light-sky-aerial-down`、`light-sky-aerial-glint`、`light-sky-aerial-horizon`：15:00 在島西邊海上 600 高，分別垂直往下、朝太陽反光、朝地平線看；`light-sky-aerial-sunward`：16:36 太陽在畫面裡、畫著光束時的海面盡頭；`light-sky-aerial-dry` 關掉 Water 從遠處看島，遠處的山與島仍淡進霧裡）；其他位置用 `--fly <x>,<y>,<z>,<yaw>,<pitch>`。
- 海面波浪模式：`smoke -Only world-waves`（`world-waves-heightmap`、`world-waves-equation`、`world-waves-gerstner`、`world-waves-blend`），或 `--waves gerstner|heightmap|equation|blend`。`world-waves-blend` 在雨中，和 `world-waves-gerstner` 同一個位置，比較兩者：Blend 的長浪上有細碎的風浪與雨滴漣漪。截圖時列車不動，`Wave Equation` 只會是平靜的海面：漣漪要手動看。
- 特殊材質：`--materials sky|screen` 開啟材質並選 `Reflections`，`--materials off` 整個關掉特殊材質（同 `Materials` 開關關閉，用來和原本的畫面對照；`Reflections: Off` 只能從選單選），設定畫面 `--menu materials`。自動執行（`--screenshot`、`--benchmark`、`smoke`）一律用預設的材質數值，不讀本機的 `data/materials.txt`，所以截圖與量測不受手動拖過的滑桿影響。鋼軌與礦車同一個位置的對照：`smoke -Only track-rails-close`（預設 `Screen`）與 `smoke -Only light-materials`（`Sky`，以及關掉材質）。對照：`screenshot -Name mat-on -AppArgs '--scenery','off','--camera','world'` 與加上 `'--materials','off'` 的同一張；展示台在平坦島北邊（z 約 -74）。
- 光線追蹤的影子（ADR 0037，只有 Vulkan 與支援的顯卡）：`smoke -Only light-rt-shadows` 和預設的 `light-shadows-ultra` 同一種畫面，影子在同一個位置、近處邊緣較銳利。`--ray-shadows on|off` 可配其他場景；`doctor` 的 `vulkan ray tracing` 那行說這張卡支不支援，不支援時畫面必須和沒加參數時一樣。
- 木支架柱腳用 `smoke -Only world-trestles-flowers`。在 `--fly 88.25,8.73,-48.04,50.43,-15.64 --time 14` 近看紫花、黃花與兩側的草。讓風吹動葉片，慢慢左右移動視角，確認花瓣和草葉沒有明暗跳動，繞到背面仍看得到。對照 OpenGL、Vulkan 光追與 DLSS Performance。
- 用 `smoke -Only garden-wind` 對照 14.9 時陰影邊緣的白花，分別看 OpenGL、Vulkan High 和只開 RT Shadows。同鏡位連看至少九秒，花和草應完整擺動，受光過渡柔和，地面光追投影仍跟著花走。對照水草和一般方塊，確認不受陸地風擺補償影響。
- 用 `smoke -Only light-rt-garden-edge` 看陰影中的白花。以同樣的 `--fly -29.95,9.6,-147.5,145,-49 --time 9` 在遊戲中只開 RT Shadows，等風吹過左右兩側。花瓣和葉片移開後，草地不可留有無風時的明亮輪廓。再開 RT Indirect Light 與 DLSS 複查。花草仍應隨風投影。
- 花園光追回歸用 `smoke -Only light-rt-garden`。飛到 `--fly -30,10,-155,145,-23 --time 14` 看白花和粉紅花，等風吹過兩個方向。花瓣不能沿交叉面整片轉暗，地上的影子要跟著花頭移動。再用 DLSS Performance 看一次。開場表演的花即使在自由飛行也走動態景物路徑，光看一般草地抓不到這個問題。`RayShadowCheck` 會固定兩個風向比對花片亮度和影子位置。固定相機與太陽，在有藤蔓的支架旁切換 RT Shadows。切換當幀應更新粗陰影圖和列車用的副本，保持設定時應沿用快取。`SceneryParityCheck` 另檢查只有枕木垂藤的低矮路段。
- 光線追蹤的反射（ADR 0037 第 2 期）：`smoke -Only light-rt-reflections`；`--ray-reflections on|off` 可配其他場景（`--rain`、材質展示島、`--camera chase`）。和關掉時比：倒影在同一個位置，海面邊緣與畫面外的東西補上了，冰與金屬照得到鏡頭背後。
- 光線追蹤的間接光（ADR 0037 第 3 期）：`smoke -Only light-rt-indirect`；`--ray-light on|off` 可配其他場景（`--camera train --u 62 --time 17` 看樹下與土坡）。和關掉時比：空曠處一樣亮，牆角與樹下較暗，沒有顆粒、沒有漏光的亮邊。
- Path Tracing（ADR 0037 第 4 期）：`smoke -Only light-path-tracing`；`--path-tracing on --frames 64` 可配其他場景。和三個 `RT` 都開時比：整體顏色一樣，邊緣平順、暗處有反彈的光、沒有亮點或整片變亮變暗。
- 個別效果：`--shadows off|low|medium|high|ultra`（`on` 是 High）、`--water-reflections off|low|medium|high|ultra`、`--underwater fast|fancy`、`--ssao off|low|medium|high|ultra`、`--particles minimal|decreased|all`、`--clouds off|fast|fancy`、`--render-scale 50|60|70|80|90|100`、`--headlight on|off`、`--graphics ultra`、`--water on|off`；`Bloom`、`God Rays` 沒有 CLI 參數，要手動切換。`smoke -Only light-graphics-classic` 是 Classic 加海，`light-graphics-classic-dry` 同一個位置不開 Water（比較兩張：海與海床只在前者）；`light-graphics-low-dry` 是 Low 不開 Water，沒有任何後製也要有天空。

## 容易騙過檢查的假象

- 高空的霧與海面遠端：單張截圖看得出光束、硬邊與反光，但從高空往下飛、轉頭時才看得出淡出是否平順，要手動飛一次。

- shader 或 frame buffer 建立失敗時，程式會靜默退回固定管線：畫面照樣有東西，只是比較平淡。所以 `--screenshot` 另外回報 `shader lighting` 那一行。
- 雨會在幾秒內慢慢變濕；只畫 5 幀時還看不出效果，所以 `light-rain` 畫 20 幀。截圖仍無法代表完全濕透的樣子，要手動看。
- 陰影閃爍、反射邊緣淡出這類問題要移動相機才看得到，靜態截圖拍不出來。
- `Height Map` 讀不到 `assets/heightmaps/waves.png`（或 exe 旁的 `HeightMap\`）時改用程式產生的替代圖，畫面仍有波浪；stderr 會寫 `WaterSurface: no height maps`，有疑問時看這行，或看 `WaterSurface: 100 height maps of 256 x 256 from ...`。

## 手動檢查

- RT Shadows：Vulkan、支援的顯卡，`Video Settings` →`Ray Tracing...` 切 `RT Shadows`：畫面立刻換、不必重開，影子位置不變；列車跑動時影子跟著車、沒有殘影；動物、風車葉片、氣球與魚也有會跟著走的影子；燈柱旁的草搖動時亮度不能跳，花草的影子跟著搖；水底（`--fly 560,-14,305,0,-45`）的影子離物體越遠越糊、邊緣隨水波晃動，不能比旁邊的沙地亮；站在樹下看地上的光點是樹葉洞的形狀。OpenGL、`Classic`、`Shadows: Off` 或不支援的顯卡時按鈕是灰的，滑上去有原因。換材質包、換島、關掉再開都不能當掉。
- RT Reflections：同一頁切 `RT Reflections`：海面的倒影不該跳位置或變黑，倒影裡的雲和岸邊不能碎成斑點或閃爍，夜裡岸邊燈光的長倒影還在，下雨時遠處沒有黑點，列車、動物、風車與氣球在倒影裡跟著動；進水下與切到俯視再回來都正常；按鈕變灰的條件和 RT Shadows 一樣（不看 `Shadows`）。
- RT Indirect Light：同一頁切換：畫面立刻換，轉動相機時陰暗處沒有拖影或閃爍，列車經過時旁邊的亮度跟著變；進水下、切到俯視再回來都正常；改視窗大小與 `Render Scale` 後不能當掉。
- Path Tracing：打開後按 `T`，相機停住約 0.1 秒後 hotbar 上方出現 `Path tracing: N samples` 並一直增加，畫面越來越乾淨；移動相機、改時間、開關任何設定都從頭算；再按 `T` 恢復成平常的畫面。編輯模式與俯視相機不會累積。放著幾分鐘不會變色或當掉。
- 特殊材質：平坦島（`--scenery off`）用 Fly 飛到北邊的展示台，繞著看：金塊是金色（不是橄欖綠），映出旁邊的草與天空；鐵塊是銀白、映出天空；鑽石與水晶頂面在太陽方向閃出細小、會隨視角移動的彩色亮點；雪面有細碎閃光；低角度看冰地板時映出展示台與樹。`Materials` 關掉時這些方塊回到原本的樣子，其他畫面完全一樣。`Materials...` 選一種材質拖動滑桿，畫面立即改變；`Reset` 回到預設；離開畫面後重開程式，數值仍在（`data/materials.txt`）；在 `Materials...` 畫面直接關視窗也一樣會存。下雨時淋濕的金屬只映一次景物（不會比晴天亮一倍）；鋼軌經過水面下或島上池塘後方時，水面上沒有多出來的倒影。Grand Tour 的鋼軌與礦車帶天空的金屬光澤，不是一片黑；正午 Grand Tour 經過岩山的岩棚與隧道（`smoke -Only light-materials-tunnel`：Chase `--u 60`；另看 `--u 59.3`）時，最後一節礦車像陰影裡的鐵，不會映出整片天空而淡成灰白色，乘客也跟著暗下來；出隧道時大約三分之一秒內漸漸亮回來，不是一格就跳亮；空曠處（`--u 22`）的列車和之前一樣；`Reflections` 切 `Sky` 時只映天空、切 `Off` 時只剩太陽高光；F3 記錄 `Screen` 的幀率差。

- `Video Settings`：`Graphics` 從 `High` 依序切到 `Classic` 再回來，每一級畫面正常、F3 第二行跟著變（`Graphics: Low (shader)` 等）；把 `SSAO` 關掉顯示 `Custom`，再打開回到 `High`；滑鼠移到各按鈕上，下方兩行說明跟著換；`Lighting: Classic` 時 Bloom、God Rays、SSAO、Block Reflections、Headlight、`Materials...` 是灰的、點了沒反應；選 `Low` 後關掉程式再開，仍是 `Low`（`data/options.txt` 有 `graphics:low`）；刪掉 `data/options.txt` 後第一次開啟，RTX／GTX 是 `High`，只有內顯的電腦是 `Medium`。`--graphics low|medium|classic` 截圖與選單選同一級一樣；`--menu video` 截到第一頁，`--menu video-light`、`video-water`、`video-scaling`、`video-rays` 截到四個子頁（`smoke -Only light-video`）。每個子頁的 `Done` 與 Esc 都回到第一頁，再按 Esc 才回遊戲選單；子頁改了預設檔管的細項，回第一頁時 `Graphics` 顯示 `Custom`。
- Lighting 在 `Shader` 與 `Classic` 間切換時畫面正常；`World` 的 `Time` 從 0 拖到 24，太陽、陰影、天空與夜晚星空連續變化。
- 約 6–7 時與 17–18 時，陽光呈金橘色，天空是深紅、往上是暗酒紅（不是灰藍），雲是淡紫與玫瑰色，太陽與月亮是方形；在海上朝夕陽看（`Time` 17.5–17.9），像使用者的夕陽參考圖：暗紅的天空與暗色的海面，只有太陽周圍一團明顯的橘紅色光暈（中心黃白、往外轉成橘紅，不是金黃）和海上的光帶最亮，地平線一圈是紅色，不是整張淡桃色的乳白，雲也不是褐色；轉身背對太陽時畫面恢復正常亮度，天空仍是紅色；日出（`Time` 6.4）同樣色彩飽滿、不泛白；太陽沉下後的暮光（`Time` 18.15–18.5）與下雨的黃昏不會因此變暗；21 時到 3 時看得到方形月亮與光暈，場景被偏藍的月光照亮、不會全黑。
- `Shadows`、`Headlight`、`Water`、`Bloom`、`God Rays`、`SSAO` 逐一開關，三種相機下都沒有黑畫面或閃爍；Water、Bloom、God Rays、SSAO 全關時仍有天空（不是一片深藍）。`Bloom` 關、`God Rays` 開時，朝太陽看仍有光束但亮處沒有泛光；反過來則有泛光沒有光束。
- Lighting 是 `Classic`、`Water` 開（`smoke -Only light-graphics-classic`，或 Fly 飛到島外）：島外是一片半透明的藍色平面海，透出底下的海床，一直延伸到地平線；關掉 `Water` 海與海床都消失。平坦島（`--scenery off`）開著 Water 時，軌道與列車的平面陰影照樣在（海在島的下面，不會蓋掉）。`--renderer vulkan` 時看起來和 OpenGL 一樣。
- Lighting 是 `Classic`、平坦島（`--scenery off --light off`）：World 相機下軌道與列車在草地上有半透明黑影，`Shadows` 關掉就消失，Top 相機沒有；影子只在島的地面上，不會畫到島外的天空或海，重疊處不會更黑。Fly 飛到島外，地平線是一片暗綠，島與列車畫在它上面。`--renderer vulkan` 時兩者看起來和 OpenGL 一樣；Lighting 開、Grand Tour 經過隧道時（`--u 60`）Vulkan 的列車也和 OpenGL 一樣變暗。
- 從高空看海（Fly 飛到最高 600，或 `smoke -Only light-sky-aerial`，正午與 15:00 各看一次）：垂直往下看時畫面中心沒有往太陽方向張開的錐形亮光束；朝地平線看，海面一路到地平線（約在水平視線下半度），在那裡和天空交成一條清楚、水平的線，海天之間沒有一條霧帶，海面上也沒有別的橫線（太陽在畫面裡時也一樣：`God Rays` 開著，反光柱一路連到地平線，中間沒有斷層），轉一圈看都一樣（正午與 22:00 朝月亮各看一次）；下雨時遠處的海仍融進霧裡。用 Fly 往旁邊飛幾百單位、再升到 600：雲留在原地往後退，頭頂的退得比遠處的快，高處的卷雲比積雲慢，升高時雲變近變大；水面倒影裡的雲跟著對上；底下的海與島清楚、不會整片泛白；朝太陽、往下約等於太陽仰角處，海面有一大片柔和明亮的太陽反光（不是一個小亮點，也不是看不到）。降到海面附近時，反光收成原本的反光路徑與細碎閃光，變化連續。
- `Shadows` 分級（`smoke -Only light-shadows-low`、`light-shadows-ultra`，或在 Video Settings 逐級切換）：`Low` 近處影子邊緣明顯較糊、遠處的山與房子沒有影子（淡出）；`Medium` 遠處有影子但比 `High` 糊；`Ultra` 近處的枕木與乘客影子比 `High` 清楚。切換的那一格不會黑畫面或當掉（可能一兩格沒有影子），`--renderer vulkan` 時和 OpenGL 一樣；`Graphics` 選 `Medium` 時 Shadows 顯示 `Medium`，`Classic` 下 Shadows 只有 ON／OFF。F3 第二行寫 `high shadows` 之類的級數；切到 `Ultra` 記錄幀率與 F3 的 Shadows 時間（內顯上應明顯較慢）。
- 用 Fly 在島上與海上飛一圈、快速轉頭：陰影跟著鏡頭，移動時邊緣不閃爍；從海上遠看整座島（例如 `Time` 16:30），遠處的山、樹與房子仍有影子，近處細影與遠處粗影的交界看不出一條線，只有島外很遠處才淡出；記錄幀率。
- 水面近看有起伏的波浪與細碎漣漪，島、樹與軌道的倒影位置正確，靠近畫面邊緣時倒影平順淡出；網格與遠處平面的交界沒有裂縫。
- 日出與黃昏的地平線（`Time` 6.6、17.75、18.5，`World` 相機，以及 Chase `--u 48` `--time 18`）：遠處的海與島淡進同一方向的天空，地平線是深紅、橘紅只在太陽附近，天空與海之間沒有一條筆直的硬邊或一整片顏色不同的「牆」；天空往上轉成暗酒紅（偏紫紅，不是褐色），不是灰藍，也不是整片粉紫；雲緊鄰太陽處帶一點橘紅，其餘是淡紫與玫瑰色；17:20–17:45 朝西看，快落下的太陽是暖金色、融在光暈裡的方塊，不是刺眼的白色方塊（18 時後太陽已在地平線下，對面升起的白色方塊是月亮）；正午看起來和以前一樣。
- 太陽沉落與升起（`Time` 17.95–18.20 與 5.80–6.06，在海上朝太陽看，或 `smoke -Only light-sky-sunset`；方塊約在 18.16（18:10）完全沉下、約 5.84（05:50）開始升起）：方形太陽碰到海平線時仍看得清楚，不會在光暈裡先消失；18:00 方塊還在海平線上時，底下的海面仍有一條金色、閃爍的反光路徑（不是銀白色，也不會先熄掉）；沉入時漸暗，陽光、海面反光與光束跟著變弱，方塊完全沉下的同時一起消失。看不到太陽時，島上不會還有一道暖色的陽光與影子；日出時陽光也不會比方塊先出現。
- 朝低處的太陽看（`Time` 6.3–7.0 朝東、17.0–17.6 朝西，在海上）：太陽周圍有光暈，但島、棧橋與海面仍看得清楚、有對比，整個畫面不會蒙上一層乳白色；樹林裡太陽從樹葉間透出時（Chase `--u 56` `--time 17.3`）仍有明顯的光束。
- 太陽還在半空時（`Time` 16.6–17.0 朝西、7.0–7.4 朝東，在海上朝太陽看，或 `smoke -Only light-sky-afternoon`）：天空是淡藍色、太陽周圍是白亮的光暈，遠處的島看得出顏色；整個畫面不會變成一片乳白或灰紫色，金色與粉紅等到太陽更低（約 17:10 後、6:50 前）才出現，中間不會有一段整片發灰的天空。
- 黃昏與夜空出現的時間（`Time` 17.9–19.5，`smoke -Only light-sky-twilight`：18:42 仍有暮光）：日落後的晚霞與暮光慢慢褪去，18:30 還是粉紅、18:45 是帶橘邊的深暮色，約 19:15 才完全入夜（原本 18:30 就全黑、月亮已高掛）；月亮在太陽沉下後隨天色變暗慢慢浮現（約 18:15–19:15）；星星約 18:45 起漸漸出現，19:40 左右完整；太陽還在、天空還是粉紅或橘色時看不到星星與極光。日出反過來：約 4:45 起天色漸亮，5:00 是藍色、5:15 轉粉紅。
- 從高處與岸邊近看海面：白浪與反光不會排成規律的格子，海面是柔和的長波紋，太陽反光是一個溫和、偏暖的亮點與寬的柔和光暈（加上 bloom），上面閃著一顆顆小亮點（見下一條），但不是灑滿整片海的白點；倒映的白雲與地平線淡色帶也不會在水面上變成一塊塊死白，近處沒有刺眼的白斑，波谷處的倒影也不會破出一塊亮色天空的洞；倒影隨波紋輕輕彎曲、看得出倒映的棧橋與島，不是碎成雜訊；岸邊碎浪沿島嶼海岸平滑彎曲（無方塊階梯鋸齒），具備起伏浪脊、傾斜浪面與浪前波谷立體感，靠近岩壁／沙灘時隨波湧上拍打並拉出漸層消散的網狀泡沫回流（不會到邊界直接消失）；海灣淺灘泡沫保有破裂孔洞，不糊成死白一片；黃昏時（約 17:15–17:45 朝西看）夕陽下的海面是一片從亮金漸層到暖橘、被小波浪打碎閃爍的寬光帶，兩側海面也帶暖色，不是一條筆直、中間過曝成死白、邊緣直接掉到灰色的白漆光柱。
- 貼近海面平視或略往下看：鏡頭正前方的近處海水也有起伏的浪，不是一片平的；鏡頭上下轉過水平線時浪不會跳動。
- 入水調色（smoke -Only show-waterline）：Classic Faithful 32x、High，對照 OpenGL 與 Vulkan 的 Auto Ride 61.8、61.95、62.1 和 62.6。鏡頭下潛前三個世界單位時，曝光、色彩及暗角逐漸變成水下效果。倒回、切鏡或浮出時，調色應跟著鏡頭深度，水面上下的幾何遮擋仍在水線切換。
- 波光粼粼（`smoke -Only light-sea-glitter`，即 `--time 6.8 --u 22 --camera chase`；另看 `--time 17 --camera world` 與正午朝太陽看海）：朝太陽看時光帶兩側的海是深藍色（不是褐色、灰白或蒙上一層奶白），光帶由浪上朝太陽那面的閃光組成：橫向的短條、月牙與碎片，聚在浪峰、浪谷是暗的，隨水面細波紋移動、一閃一閃；一層柔和的閃光加上少數更亮、帶 bloom 光暈的尖峰；地平線處最密、融成最亮的一道，往畫面下方（近處）越來越稀，前景大半是深藍的海、只有零星幾片；離開光帶中軸很快變暗，反光以外的海面沒有；放大看閃光邊緣是圓滑的，不是一格一格的白色鋸齒，也不是糊成一片的奶白；棧橋與軌道的影子裡、島上瀑布的直立水面沒有，雲變厚時連最亮的閃點也一起漸暗、雨天沒有，夜晚很淡，內灣與島上的水較少也較暗；反光邊緣的閃點漸漸淡出，不會沿一條線突然切掉。不是撒在整片海上、大小亮度都一樣的白點（鹽巴），也不是一塊塊白色泡沫（上午、太陽還高時從高處往下看海，近處的閃光是一粒粒很亮、帶光暈的小亮點，不是一團團霧白、像泡沫的斑塊；早上 9 點朝太陽低角度看近處的海，閃點是彼此分開、帶一點暖色的細小亮點，不會擠成一小簇純白、像碎浪花）；鏡頭移動時亮點跟著水面，不會黏在畫面上，遠處也不會變成閃爍的雜訊；在實機以高幀率（約 120 fps）轉動鏡頭時，近處的亮點不會碎成一片閃爍的白點。
- 波光與深藍海面的邊界（`--time 17 --camera world`，在離世界原點幾百格的海上朝太陽看，再轉動、平移鏡頭）：亮點固定在水面上，不會隨轉頭橫向滑動；斜看（視線與 x、z 軸各約 45°）也不會出現摩爾紋。朝太陽看光帶旁的珊瑚礁與淺沙地時，看得到海底的淺水保留原本的青綠色，只有看不見海底的深水變成深藍；深水與淺水之間是漸變，不是一塊塊泛白的斑塊。
- 海水像真的海而不是游泳池：開闊海面是深藍色，從高處斜看只隱約看得到海底，看不到一整片清楚的方塊，浪頂不會整片泛青；岸邊淺沙與島西側的淺海珊瑚礁仍是清澈的青綠色、看得到珊瑚：珊瑚隔著水先失去紅色（粉紅、紫偏向藍紫，紅色變深，綠色仍是綠色），顏色飽和、不發灰，從高處看不像一塊塊鮮豔的彩虹地毯；白天從高處看（`Chase` `--u 44` 正午）沙灘外的淺海是柔和、帶一點沙色的淡青綠（aquamarine），往外才漸深成藍寶石色，不是一整條刺眼的螢光青；貼近海面看時倒影被細碎的波紋打散成一條條，不像一片玻璃。
- 正午經過惡地峽谷（Chase 與 Train `--u 35`）：峽谷裡窄窄的水道是平靜的藍綠色，只在岩壁邊有細細一條白沫，不是整條白浪；Train 視角的枕木上沒有一團團白色光暈。從高處看島（`World` 正午）：岸邊的白浪只在最靠岸的一兩道，沿岸一段強一段弱，淺海裡沒有一圈圈像等高線的白線；面向外海的海灘照樣有捲浪與泡沫。
- 天上只有一種雲：柔和、會飄動的雲層，沒有方塊狀的白色積木雲。`Time` 依序調到 5、7、12、17、19、21、24 時（`World` 相機），雲正午是白色，日出、黃昏染成暖色，夜晚暗淡；`Rain` 開啟時雲和天空一起轉成灰色。
- 非寫實畫風（`Renderer` 選 OpenGL 並重開）：`Video Settings` →`Style` 依序切 `Toon`、`Sketch`、`Painterly` 再回 `Natural`，畫面立即改變、不閃黑。`Toon` 的方塊、列車、棧橋外緣有描邊，光影是分明的色階，樹葉與海浪本身的紋理不會被描成一片雜訊，岩壁的陰影不會被切成三角形，日出朝太陽看（`--time 6.4`）時雪山上也沒有一格格的深色三角，天空保留暖色霞光、不變成一片白；夜晚是分層的深藍，不會整片變成亮藍，也不是只有黑線的一片暗；遠處被霧、雨或海水吞掉的東西（`World` 相機左側遠方的棧橋、水下隧道的盡頭）不會被描邊重新畫出來，近處的輪廓照樣有；`Sketch` 整個畫面像鉛筆畫在米白紙上，天空幾乎是白紙、暗處排線較密；整張偏亮的日出也看得到雪山背光面的排線，不是白紙上只有幾條線框；`Painterly` 的平坦區域是一塊塊筆觸，邊緣仍清楚。水下與夜晚也能切換；`Sketch` 在暗的隧道裡仍看得清列車。`Top` 相機（編輯控制點用）不套畫風，維持原貌。`smoke -Only light-style-toon`、`light-style-sketch`、`light-style-painterly`。
- 水面光學：`World` →`Reflect` 切到 `Sky`，海面與池塘只映出天空（沒有島、棧橋、列車的倒影），也看不到海底與珊瑚，水色是均勻的深藍；黃昏時是深藍水面映著暖色天空，不會變成棕色；水下的畫面不變。切回 `Scene` 後與原本完全一樣。`smoke -Only world-water-sky`。Renderer 選 Vulkan 重開後切 `Sky`，海面同樣只映天空、看不到海底。
- 海面波浪模式：`World` →`Waves` 或按 `V` 依序切到 `Height Map`、`Wave Equation`、`Blend` 再回到 `Gerstner`，每次切換畫面不閃黑、海面沒有破洞或接縫。`Height Map` 的波浪大小不一、方向交錯，從高處看不會排成格子，持續播放沒有跳格；`Wave Equation` 預設是平靜的海面。
- 時間停止：下雨、列車行駛時按 `T`，快捷欄上方出現黃字 `Time is frozen (T to resume)`，列車、海浪、雲、雨絲與動物全部停住；五種相機都能轉動、移動，Fly 能飛。停住時按 `P` 列車不動，`Time` 與 `Rain` 立刻生效，`B` 丟的石頭在恢復後才出現漣漪。按住 `T` 只切換一次；再按 `T` 從同一刻繼續，不跳動。`Quit to Title` 後再進世界是沒有停住的。
- 漣漪：`Wave Equation` 下用 World 相機在海面上按 `B`（或 Fly 關掉 `Edit` 後右鍵對著海面），落點出現一圈圈往外擴散的漣漪，幾顆一起丟時會互相干涉，十幾秒內慢慢平息；移動相機時漣漪留在原處。`Grand Tour` 列車衝進海面處有一圈水花、沿著水面跑時拖出尾流；開 `Rain` 時鏡頭附近海面布滿小漣漪。潛到水下抬頭看，水面的扭曲跟著漣漪動。記錄幀率（F3 的 `Water & glass`）。
- `Rain` 開啟約 6 秒內天空轉陰，出現雨絲與水面漣漪，草地出現會反光的水窪，水窪裡有雨滴漣漪；牆面與方塊側面斜看時有柔和的濕潤光澤與往下流的水痕，不是只有頂面反光。
- 濕的表面（下雨時被淋到的牆與地面、水面上方一兩格的岸邊岩石與棧橋柱子）斜看時映出一點天空的光，像有一層水膜；草、花、藤蔓這類會搖動的植物不會。
- 屋簷下與樹下較乾，岩山隧道與屋內地面不濕也不反光；草與花不會蒙上灰藍的水膜；關閉 `Rain` 後約半分鐘變乾。
- Lighting 是 `Classic` 時草與花仍正常顯示（沒有被 alpha test 吃掉）；`Rain` 開時只多了雨絲（見下面第 3e 期），草地、天空與光線不變。
- 光影的質感（對照使用者給的光影包參考圖）：正午與下午陽光清澈明亮，與偏天藍的柔和陰影拉開立體對比；日出朝太陽看（`--time 6.4`），雪山背光面仍有明暗、方塊稜角清楚，整張不泛奶白；逆光看樹冠與草，被太陽照到的葉子背光面透出暖黃綠光、在別的樹冠陰影裡不發亮；草地與樹葉在陽光下不是螢光綠，淺海的青色不刺眼，整體色調協調；`God Rays` 開啟、早上在竹林或樹林裡朝太陽看，看得到從樹葉間隙落到地面的柔和光束（白天也有、黃昏更明顯）；夜晚淺海與海底沒有晃動的焦散亮紋，不會像白天一樣發亮；只有海鞘附近的珊瑚與海水帶一圈冷白轉青綠、往外漸淡的微光（見 `underwater.md`）。
- 雲層、雲影與夜空細節：晴天抬頭可見具立體明暗與朝太陽銀邊的積雲及高空薄卷雲，陸地與海面有柔和移動的雲影（黃昏低角時平滑不閃爍、雨天淡出）；下雨時雲層蓋滿天空但仍有厚薄不均、較暗的雨雲腹部，不是一整片平的灰，海面轉成暗沉的灰藍綠，不是晴天的寶藍；晴朗夜晚可見帶微弱冷暖色溫的雙層星空、斜貫天頂的柔和銀河微光，以及雲層後方的極光：背對月亮那側天空一兩道彎折的光幕，下緣清楚、往上由青綠淡成藍紫，光束筆直下垂（不會從天頂放射、沒有一層層橫條格紋，月亮周圍與頭頂沒有；月亮高掛時變淡；雨天、白天與日落後的粉紅暮光裡都不出現，天完全黑了才有）。極光不是每晚都有：大部分時間沒有，偶爾出現一到六分鐘再淡去（看動畫時鐘：開程式後約 6 分鐘第一次出現、約 12 分鐘淡去，之後相隔最多約 15 分鐘；剛開程式與 `--screenshot` 的前幾分鐘沒有），出現時也比村莊與棧橋的燈光暗，不會搶過燈光；天空與夕陽漸層無明顯 8-bit 色帶；遠山與海面在低空帶有柔和的大氣透視微霧與逆光散射。
- 水面與濕地反射細節：島上池塘、溪流是偏暗、不太看得進去的青綠色（只有最淺的岸邊看得到水底），倒影是柔和的灰青色而不是飽和的藍天，斜看映出飄動雲層、黃昏霞光與夜晚極光；樹冠下的水映出暗綠樹影；瀑布落水面帶有柔和流動白沫絲與落水池浪花；海面平面反射在畫面邊緣自然融進天空反射不拉扯，SSR 倒影平滑無水平斷層且不把明亮天空漏暈到暗樹幹邊緣；夜晚海面月亮倒映呈柔和的銀藍色波光（非橘色），夜晚燈籠、熔岩與極光在水面保有自然倒影；雨天水窪同步倒映天空、雲層、極光與柔和反光，樹幹與鐵軌邊緣沒有 SSAO 暗暈。
- 光源：`Time` 調到正午時路燈只有燈籠本身微亮，周圍地面不偏橘；19 時後與夜晚，燈籠在地面與牆上灑出由暖金過渡到暖橘的柔和微閃暖光；岩山隧道裡白天也看得到燈籠壁龕的光；熔岩在夜晚照亮周圍；軌道旁樹林裡吊在樹冠下的燈籠，夜晚照亮周圍的樹葉與樹幹，棧橋的燈籠照亮自己那座的托梁與柱子上部。
- `Blend`：靠近看長浪上有細碎、方向交錯的風浪，不會排成格子或條紋；`B` 丟石頭、下雨、列車入水時出現漣漪且不切換模式；停止擾動十幾秒後漣漪已經平靜，海面不跳動。F3 的 `Ocean`／海面成本和 `Gerstner` 相近（比 `Height Map`、`Wave Equation` 低）。
- Water Reflections（ADR 0032 第 3b 期）：`smoke -Only light-water-reflections-off` 水面只映天空（沒有島、棧橋、列車的倒影），`light-water-reflections-ultra` 倒影比預設的 High 清楚（半解析度），兩張都不能黑掉或出現一塊塊破洞；Video Settings 裡 Water Reflections 循環 Off→Low→Medium→High→Ultra 時畫面即時跟著變、不閃黑、不當掉，Low 的倒影較糊、Medium 沒有近處畫面反射（SSR）。F3 的 Graphics 行寫出 `<level> water reflections`（Off 時不寫）。Video Settings 每一頁在 240 單位高的視窗（`--size 480x240` 或 100% DPI 的 `1180x720`）都完整列出，`Done` 在畫面內，不需要捲動。OpenGL 與 Vulkan 同一級看起來一樣。
- SSAO、Particles、Clouds（ADR 0032 第 3c 期）：`smoke -Only light-clouds-off` 天空沒有雲、地面與海面沒有雲影（天空仍有漸層、太陽與光暈），`light-clouds-fast` 雲還在但較平、細節較少，`light-ssao-ultra` 和預設的 High 幾乎一樣（角落與方塊接縫的陰影較平滑、不更黑），`light-rain-particles-minimal` 雨絲明顯比 `light-rain` 少但仍均勻分布（不是只剩一角）。Video Settings 裡 SSAO 循環 Off→…→Ultra、Particles 與 Clouds 循環時畫面即時跟著變、不閃黑；F3 的 Graphics 行寫出 `<level> SSAO`、`decreased particles`／`minimal particles`、`fast clouds`／`no clouds`。OpenGL 與 Vulkan 同一級看起來一樣。
- Classic 的雨與頭燈（ADR 0032 第 3e 期）：`smoke -Only light-graphics-classic-rain` 鏡頭附近有一條條細細、半透明的淺藍斜雨絲，遠處沒有（離鏡頭約 24 格內才畫），不會蓋住整個畫面也不會一閃一閃；Video Settings 的 Particles 調到 Minimal 時明顯變少；`Rain` 關掉後約兩秒內慢慢停。`light-graphics-classic-headlight` 與 `light-graphics-classic-no-headlight`（Train 視角）比較：開頭燈時前方軌道與地面有一圈偏暖的亮區（Classic 一直是白天，所以不會很強，但並排看得出來），邊緣是一格一格的（逐頂點光）；關掉就沒有。Video Settings 在 Classic 時 `Headlight` 與 `Particles` 可以按、不是灰的，說明文字是 Classic 的；Classic 改 Particles 顯示 `Custom`，F3 寫 `minimal particles`。OpenGL 與 Vulkan 看起來一樣。清單捲動：按鍵設定、材質包與軌道清單，滑鼠滾輪一格捲一列，快速轉好幾格就捲好幾列；觸控板兩指慢慢滑時一列一列順順地捲，不會每一下都跳一列。
- 第 4 期的校正（ADR 0032）：`smoke -Only light-rain-reflections-medium` 與 `light-rain`（High）比較：下雨時地上的水窪與濕牆在 Medium 只映天空與日月的亮點（沒有方塊、軌道的倒影），High 映得出近處的東西；兩張都不能黑掉或一塊塊破洞，OpenGL 與 Vulkan 一樣。`light-graphics-low` 的水面只映天空（Low 預設檔的水面倒影是 Off）。`--shadows medium` 近處影子比 High 糊一些、遠處仍有影子。`Shadows` 切到 Off 再切回 High 時不閃黑、不當掉；工作管理員的專用 GPU 記憶體在 `Low` 預設檔不再比 `Medium` 多。用 `--benchmark` 在場景 A、D 量 `--graphics low|medium` 與 `--rain on --water-reflections medium|high`，和 PR 內文的數字比。
- Ultra 與 Render Scale（ADR 0032 第 3d 期）：`smoke -Only light-graphics-ultra` 和預設 High 同一個位置，陰影、水面倒影更清楚，不能黑掉或破洞；`light-render-scale-50` 整個 3D 畫面變軟（像放大的圖），但沒有偏移、沒有只畫在左下角一塊、邊緣沒有黑邊，F3 與選單文字仍然銳利。Video Settings 的 Graphics 循環到 Ultra，F3 的 Graphics 行開頭是 `Graphics: Ultra`；Render Scale 循環 50%→…→100% 時畫面即時跟著變、不閃黑、不當掉，切 Graphics 預設檔不會改到它，Classic 時變灰；F3 寫出 `<n>% render scale`（100% 時不寫）。視窗拉大縮小、切全螢幕（F11）時仍然填滿。OpenGL 與 Vulkan 看起來一樣。

## Cinematic Ride

用 Classic Faithful 32x 連看 Auto Ride 30–34 秒。`show-vent`（31.5 秒）左側先噴出小股熔岩，`biome-strider`（32.1 秒）應看得見兩隻熔岩行者。`show-eruption`（32.55 秒）熔岩分批向上拋，越高越細，不能出現直柱和懸空黑塊。看 `show-spatter`（33.15 秒）落回湖面的熔滴轉為暗紅、濺起小火點，`show-crater`（33 秒）右彎仍清楚。兩波噴發只在自動演出出現，直接跳到對應秒數和連續播放的軌跡應一致。

用 Classic Faithful 32x 跑 `smoke -Only show-finale`。118 秒左右兩側扇形煙火展開，`show-finale-pair`（118.95 秒）粉紅與青色雙球的倒影應分開，`show-finale-willow`（119.7）左右金色細尾下垂，中央白星不受遮擋，`show-finale-hold`（120 秒）停車時中央金色大球內仍看得見白星。用 Auto Ride 連看 116–120 秒，確認火花逐漸下墜、變色並交錯閃爍，最後定格不清空。比較 OpenGL 和 Vulkan 時使用相同的 `--director` 與 `--tour-at`。

比較 `show-crater`、`show-reef` 和 `show-finale`。白天海底保持明亮，穿過水晶隧道後才進入暮色，火箭升空後有短暫爆閃、拖尾和閃爍，113.5 秒看五角星，118 秒多發煙火可在海灣中反射。Esc 應恢復先前的時間和天氣。完整操作見 [啟動與選單](startup-and-panel.md)。

### 海灣夜間反射與折射

用 Classic Faithful 32x 比對 smoke 的 `track-rails-sunset` 和 `bay-reflection-night`。在 Vulkan High 與 OpenGL High 以 `--tour-at 112.3 --director` 檢查岸邊倒影、近水波紋和透水處的色階。連續播放到結尾，留意畫面邊緣的反射接縫與接觸泡沫。共用的螢幕空間反射也用於濕地與反光材質，需一併檢查雨景。

## DLSS 與 DLAA

Esc → Video Settings → DLSS & Scaling 第一排切換。確認 `dlss-settings` 右側尺寸、`dlss-quality` 和 `dlss-dlaa` 的鋼軌、海面與乘客，移動時注意殘影。切換 Graphics 預設檔和重開應保留模式。Classic、OpenGL 與靜態 Path Tracing 累積時不應套用 DLSS。詳見 [啟動與面板](startup-and-panel.md#nvidia-dlss)。

用 `dlss-motion-land` 與 `dlss-motion-reef` 確認氣球與海中生物的輪廓。`VulkanGameCheck --require-validation` 讀回氣球與魚群運動向量，首幀、靜止與切鏡應歸零。遊戲中解除暫停，觀察移動邊緣是否拖影。

Frame Generation 及 3× 到 6× Multi Frame Generation 使用相同的深度與運動向量。依[前景測試](startup-and-panel.md#frame-generation)確認實際呈現數，特別看海面、車頭和移動中介面。
