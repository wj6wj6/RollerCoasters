# ADR 0032：Video Settings：畫質預設檔與細項

日期：2026-12-13
狀態：採用（第 1–4 期）

## 背景

原本的 `Lighting` 畫面只有幾個開關，其中 `Light+` 不是「光影」開關，而是在兩條完全不同的繪製路徑之間切換：開著走 shader 路徑（`renderAdvancedFrame()`、Vulkan 的 `VulkanSun`／`VulkanSea`），關掉走課程原本的固定管線。海、海床、天空、雨、特殊材質、頭燈都只寫在 shader 路徑裡，所以關掉 `Light+` 連海都不見。畫面也沒有分級，想在內顯（AMD 860M）上跑快一點，只能一個個關掉效果；設定除了 Renderer 以外每次開啟都回到預設。

## 決策

照方塊遊戲的 Video Settings 改成「一個預設檔 + 細項」，分四期做（規劃見 2026-12-09 的「畫質選項拆分規劃」）。

第 1 期（本次）只動設定層，渲染器照舊讀同樣的開關：

- 新增 `GraphicsSettings`（`src/App/GraphicsSettings.*`），取代 `SceneSettings` 裡的 Lighting 區塊，成為 `SceneSettings::graphics`。最上面的 `Graphics` 循環 `Classic`／`Low`／`Medium`／`High`，`apply()` 一次設好細項；改了任何細項，`match()` 認不出是哪個預設檔時顯示 `Custom`（改回去就恢復）。`High` 等於加入預設檔前的畫面，所以既有的截圖與 parity 檢查不變。
- 預設檔只決定畫得多精細，不決定世界裡有什麼：`Water`、`Rain`、`Scenery`、`Waves` 留在 `World`，`Time` 也搬到 `World`。`Headlight` 與 `Materials` 是 Bells & Whistles，任何預設檔都不改。
- `Lighting` 細項是 `Shader` 或 `Classic`（原本的 `Light+`）；`Classic` 用不到的細項變灰並在說明寫「Needs Lighting: Shader」。滑鼠移到按鈕上時，按鈕下方兩行說明它做什麼，像方塊遊戲的提示。
- 全部寫進 `data/options.txt`（和 renderer 同一個檔，`graphics:`、`lighting:`、`shadows:` … 一行一個），改了就存。第一次開啟（檔案裡還沒有 Video Settings）時，`main.cpp` 用 `VulkanProbe::probe()` 看 Vulkan 會選的卡：是內顯就用 `Medium`，否則 `High`，並寫入。自動檢查（`--screenshot`、`--benchmark`）不讀存的設定，從 `High` 開始，`--graphics` 選預設檔，`--light`、`--shadows`、`--materials` 再改細項。
- F3 的第二行改成 `Graphics: High (shader, shadows, bloom, SSAO, screen reflections)`；海與雨移到 `World:` 那一行。
- 選單：`Options`／Esc 的 `Lighting...` 改成 `Video Settings...`；`--menu video`（舊的 `--menu lighting` 照樣可用）。

| 細項 | Classic | Low | Medium | High |
| --- | --- | --- | --- | --- |
| Lighting | Classic | Shader | Shader | Shader |
| Shadows | On（平坦島的平面陰影） | Off | On | On |
| Bloom | Off | Off | On | On |
| God Rays（第 2 期） | Off | Off | Off | On |
| SSAO | Off | Off | Off | On |
| Block Reflections | Off | Off | Sky | Screen |

第 2 期拆耦合，海是世界的東西、不是畫質的東西：

- `Classic` 也畫海：`World > Water` 開著時，固定管線先畫海床（`OceanWorld::draw`，不畫魚，因為 Vulkan 的魚要太陽的資料），畫完島與軌道後蓋一層半透明的平面海（`ClassicFrame::kSeaColour`，在水位、不寫深度，伸到地平線的三倍遠，蓋過海床 3500 外的遠沙，不會在海與天之間露出一條米色帶）。固定管線畫海床時和島一樣用 alpha test 切掉水草與珊瑚的透明處（`OceanWorld::draw()` 沒有 shader 時）。海床與平面海都在平坦島地面（y = 0）之下：被島擋住的地方 stencil 保持地面的標記，平面陰影照畫，看得到海的地方才清掉（OpenGL `setupUnder()`，Vulkan `Stencil::Under`）。規則在 `ClassicFrame::seaWanted()`，OpenGL（`TrainView::drawClassicSea*`）與 Vulkan（`VulkanRide::classicSea()`、`VulkanScene` 的海床）照同一個規則畫；`ClassicParityCheck` 第 4 張比兩邊的平面海。海床載入只看 `Water`，不再要 Lighting。
- shader 路徑一律畫天空並做色調映射（`PostEffects::init()` 成功就走後製），不再要 Water、Bloom、SSAO 其中之一開著；以前三個都關時天空不見、畫面直接輸出 LDR。
- `God Rays` 從 `Bloom` 分出來，有自己的細項（`godRays:` 一行）：Bloom 只管泛光，God Rays 只管太陽光束，合成時兩個分開加（`SeaGlsl` 的 composite、`VulkanSeaPost`）。只有 `High` 開 God Rays，`Medium` 的 Bloom 不再附帶光束。#147 存的設定檔沒有 `godRays:` 這一行：有預設檔名就照預設檔，`graphics:custom` 則跟著它的 `bloom:`（那時 Bloom 也畫光束）。色調映射只在光束有顏色時才讀光束圖。
- `Classic` 的雨絲與頭燈當時還沒做，仍顯示「Needs Lighting: Shader」；第 3e 期補上。

第 3 期分級，一項一個 PR。各級畫多少由共用的 `RenderPlan`（`src/Render/Common/RenderPlan.*`，像 `SeaPlan`）算一次，OpenGL 與 Vulkan 只照著做出那個大小的圖：

- 3a 陰影：`Shadows` 從開關變成 `Off`／`Low`／`Medium`／`High`／`Ultra`（`GraphicsSettings::Shadows`，`shadows:` 一行寫 `off`…`ultra`）。`RenderPlan::shadows()` 給兩張陰影圖的邊長：Low 只有鏡頭附近一張 1024（沒有遠處的粗圖，陰影過了細圖就淡出，和顯卡做不出粗圖時一樣）、Medium 2048＋2048、High 2048＋4096（加入分級前的大小，畫面不變）、Ultra 4096＋4096；不認得的級數照 High。`Medium` 預設檔的陰影改成 Medium，`Low` 仍是 Off。切換時 `AdvancedLighting::setShadowSizes()`、`VulkanSun::setShadowSizes()` 重做陰影圖（Vulkan 先等顯卡做完手上的幀，再把每個 descriptor set 指到新圖，海的 set 也跟著重寫一次；水面陰影的 PCF 也照細圖的 texel），新圖在下一次陰影 pass 前是空的；做不出來（記憶體不夠）就退回 High 的大小，且同樣的級數不再每幀重試。啟動時就照存的級數做圖（`VulkanScene::Setup`、`init()` 之前的 `setShadowSizes()`），不先做 High 再重做。`Classic` 的平面陰影沒有圖，所以只有開關：任何一級都算開，`Classic` 預設檔不因級數變成 Custom。舊的 `shadows:on` 保留預設檔那一行給的級數（Medium 存的檔讀回仍是 Medium），沒有預設檔時是 High；`--shadows on` 也是 High。
- 3b 水面反射與水下：新增 `Water Reflections`（`Off`…`Ultra`，`waterReflections:` 一行）與 `Underwater`（`Fast`／`Fancy`，`underwater:` 一行）。`RenderPlan::waterReflections()` 給鏡像倒影畫不畫、它佔視窗的幾分之一、要不要在畫面上追光線（SSR）：Off 不畫倒影也不追（水面只反射天空，`uPlanarOn` 為 0）、Low 倒影 1/8 不追、Medium 1/4 不追、High 1/4 加 SSR（加入分級前的畫面）、Ultra 1/2 加 SSR（[ADR 0031](0031-quarter-reflection-one-material-ray.md) 省掉的半解析度倒影）。換級時只重做倒影那張圖（Vulkan 等手上的幀做完、重寫讀它的 set）；Off 不畫也不讀倒影（夜裡岸燈的倒影條紋也一起關掉），倒影圖保持原本大小不重做。`RenderPlan::underwater()` 給水下光柱沿每條視線走幾步：Fancy 40、Fast 16。原本想讓 Fast 整個不畫光柱，但光柱那一趟也帶著水裡散射的全部光，拿掉後水下整片變暗，所以 Fast 只少走幾步（圖、半解析度與模糊不變，亮度和 Fancy 差不到 1%）。
  光柱的步數上限用三元運算子夾住：GLSL 1.20 沒有整數的 `clamp()`，AMD 的編譯器拒收，`SeaParityCheck` 因此用 `glslangValidator` 嚴格編譯每個 OpenGL program。`Video Settings` 多了一列後，在 240 單位高的視窗（1180×720、100% DPI）放不下，Lighting 到 Fullscreen 這幾列改成可用滾輪捲動的清單（方塊遊戲的 Video Settings 也是清單），`Done` 一直在畫面內。預設檔：Low 是 Low＋Fast、Medium 是 Medium＋Fancy、High 是 High＋Fancy；`Classic` 沒有這兩項。`--water-reflections`、`--underwater` 可從命令列改。
- 3c SSAO、粒子、雲：`SSAO` 從開關變成 `Off`…`Ultra`（`ssao:` 一行寫級數），`RenderPlan::ssao()` 給每個像素在上方半球探幾個點：Low 8、Medium 12、High 16（加入分級前的畫面）、Ultra 24，shader 的迴圈上限是 24、照 `uSamples` 提早停。舊檔的 `ssao:on` 讀成預設檔那一行給的級數，沒有時是 High；`ssao:off` 是 Off。新增 `Particles`（`Minimal`／`Decreased`／`All`，`particles:` 一行）與 `Clouds`（`Off`／`Fast`／`Fancy`，`clouds:` 一行）。`RenderPlan::particles()` 給雨絲與水下浮游微粒、氣泡畫幾成：All 全部、Decreased 一半、Minimal 四分之一（`particleCount()` 四捨五入、有就至少 1）；氣泡改成先排每個來源的第一顆，再排第二顆，取前面幾成時每個來源都還有氣泡。
  `RenderPlan::clouds()`：Fancy 天空的雲照舊（5 層雜訊、往光走 3 步），Fast 用倒影一直以來的簡化畫法（3 層、1 步），Off 不畫雲也不畫雲影（不烤雲影圖，`uCloudArea.w` 設成 -1 讓 shader 直接回 1）；鏡像倒影圖裡再畫一次的天空和天空同一級；水面與濕地自己算的天空（倒影圖照不到的遠處、水窪）本來就一直用簡化的雲，維持不變，Off 時也沒有。SSAO Off 時兩個 renderer 都不跑 SSAO 那幾趟（`Ssao::on`）。預設檔：Low 是 SSAO Off＋Decreased＋Fast、Medium 是 Off＋All＋Fancy、High 是 High＋All＋Fancy；`Classic` 沒有這三項。`--ssao`、`--particles`、`--clouds` 可從命令列改。`Video Settings` 多一列 Particles／Clouds。
- 3d Ultra 與 Render Scale：新增 `Ultra` 預設檔（`graphics:ultra`）：High 再把 Shadows、Water Reflections、SSAO 都調到 Ultra，其他和 High 一樣。ADR 0031 省掉的四條材質光線沒有放進來：那要多一個細項，留給第 4 期看量測再決定。新增 `Render Scale`（50%、60%…100%，`renderScale:` 一行，`--render-scale`），和 Headlight、Materials 一樣不受預設檔影響：shader 路徑的 3D 畫面（場景、倒影、後製的每張圖）照 `RenderPlan::renderSize()` 縮小畫，色調映射時用線性取樣拉滿整個視窗，介面、F3 與編輯把手仍是視窗原本的大小。OpenGL 是 `TrainView::drawAdvanced()` 把縮小後的寬高交給 `renderAdvancedFrame()`（輸出的 viewport 仍是整個視窗）；Vulkan 是 `VulkanSea::setRenderScale()`，`prepare()` 照比例做圖，大小變了就重做（先等手上的幀做完）。`Classic` 直接畫進視窗，沒有這項（變灰）。
- 3e `Classic` 的頭燈與雨：頭燈是固定光源多一盞聚光燈（`BlockMesh::Spot`，OpenGL 的 `GL_LIGHT3`），位置與方向和 shader 路徑同一個算法（`headlightPose()`），錐角 31°、指數 16、照距離平方衰減，每個頂點算一次（Classic 本來就是逐頂點光）。Classic 一直是白天，三盞固定光加起來在朝上的面已經到 1，頭燈若照固定管線一起相加再截斷就幾乎看不見，所以方塊（OpenGL 的 `BlockMesh` shader、Vulkan 的 `blocks.vert`）把頭燈的光放在截斷之後另外加上（`glow`），地上與前方方塊才看得到一圈暖光；軌道、列車這些 OpenGL 用固定管線畫的東西照固定管線的算法（Vulkan 的 `models.vert` 跟著），只有背光面看得出來。`fixedLights()` 讀得回這盞聚光燈，Vulkan 的 `FrameData` 後面多四個 vec4。
  雨用 shader 路徑同一組種子與落下算式（`SeaPlan::rainSeeds()`、`particles.vert` 模式 2），在處理器上算出每條雨絲的兩端（`ClassicFrame::rainLines()`），數量一樣看 `Particles`，兩個 renderer 都畫成一像素寬、半透明的線（`kRainColour`），測深度不寫深度，最後才畫（蓋在平面陰影上）；一種顏色沒辦法淡出，所以離鏡頭超過雨箱 0.4 倍的雨絲不畫（shader 路徑在 0.3 到 0.5 倍之間淡出），腳在水面下的不畫，鏡頭在水下或 Top 不下雨。雨量照 shader 路徑一樣慢慢變（`SunLight::Weather`）。`Video Settings` 在 Classic 不再把 `Headlight` 與 `Particles` 變灰，Classic 的預設檔也看 Particles（改了是 Custom）。順便修了清單捲動：滾輪一格捲一列，一次轉很多格就捲很多列，觸控板的小數累積成一列才捲（`ui::Gui::wheelRows()`，`Video Settings`、按鍵設定、材質包與軌道清單都用它），以前不管轉幾格每一幀只捲一列。

最後一期：

- 第 4 期在 AMD 860M 與 RTX 5060 上用 `--benchmark` 量每個預設檔（場景 A–D）與從 High 一次只改一個細項（場景 A、D）的耗時與顯示記憶體；GTX 1650 那台裝 Arch Linux，程式只有 Windows 版，沒有量。860M 最重的場景 D：Low 9.1 ms、Medium 14.4 ms（69 fps）、High 17.2 ms、Ultra 22.4 ms，所以內顯仍從 `Medium` 開始。量到四個花了時間卻看不出差別的地方，照著改：
  - `Shadows Medium` 改成近處 1024 加遠處 2048。原本 2048＋2048 和 High 一樣貴（860M 只省 0.1–0.5 ms）：遠處的粗圖有快取（ADR 0030），每幀重畫的是近處的細圖。
  - `Shadows Off` 不再留著 High 大小的圖（2048＋4096 約 90 MB，`Low` 預設檔因此比 `Medium` 多用 94 MB），改成 Low 那張 1024 的小圖；仍然不畫陰影 pass。`Classic` 的平面陰影不用圖，Vulkan 在 Classic 也只留這張小圖（`RenderPlan::shadowMaps()`；OpenGL 在 Classic 本來就不做圖）。
  - `Low` 預設檔的 `Water Reflections` 改成 Off：1/8 的倒影在 860M 仍要多 1.1–2.2 ms。舊設定檔寫著 `graphics:low` 與 `waterReflections:low` 的，讀回會是 `Custom`（細項為準，見取捨）。
  - 下雨在 860M 多 1.3–2.3 ms，且 Particles 設 Minimal 也一樣：錢花在濕地面那一趟（整趟先複製一次畫面，每個像素再沿反射方向走最多 32 步、細找 6 步），不在雨絲。現在水窪與濕牆照 `Water Reflections`：High 與 Ultra 才追蹤畫面（`uSsrOn`，和海的 SSR 同一個開關），以下只反射天空與日月的亮點（畫面仍要複製：濕地面讀它的 alpha 與深度）。
  - 其他不動：SSAO、Clouds、Bloom、God Rays 各省 0.2–0.75 ms，畫面差別明顯，留在原本的預設檔；`Ultra` 在 860M 已經 45 fps，不再加 ADR 0031 的材質光線；陰影的涵蓋範圍不必依級數縮放（Low 已經靠拿掉粗圖省下大部分）。量測報告在 PR 內文。

四期做完後的整理（2026-12-26，行為不變）：每個細項的名稱、選項、各預設檔的值、`options.txt` 的行、命令列參數、F3 的字原本分開寫在 `GraphicsSettings.cpp` 的六處，加上 `AppControl` 與 `TrainWindow` 各兩處和 `GameMenu`，新增一個開關（像 ADR 0037 的光追）要每處都記得改。現在是 `GraphicsSettings.cpp` 最上面的一張表，一個細項一列（`GraphicsDetail`），`apply()`、`match()`、讀寫檔、`summary()`、命令列與 `--help`、選單按鈕都照表做。

- 值仍是 `GraphicsSettings` 的成員（`graphics.bloom`），表用成員指標指到它，所以兩個渲染器的程式不必改，也不必用字串或編號查值。
- 選單的說明文字與按鈕位置留在 `GameMenu`：那是版面，且有幾個按鈕（光追、Classic 的 Shadows）有自己的條件。
- 例外也寫在表裡而不是散在程式中：Shadows 與 SSAO 以前是開關，檔案裡的 `on` 仍讀得懂；`--light` 收 `on`／`off`，檔案寫 `shader`／`classic`。只有 `--materials`（一個參數設 Materials 與 Block Reflections 兩項）不在表裡，仍由 `AppControl` 自己讀。

分頁（2026-12-29）：加入光追、DLSS 與 Frame Generation 後，同一個清單有 12 列 24 個按鈕，在 240 單位高的視窗要捲動才看得完，狀態欄與開關也混在一起。改成第一頁只留預設檔與視窗、renderer 的設定，細項依用途放到四個子頁（`GameMenu::Screen::VideoLight`、`VideoWater`、`VideoScaling`、`VideoRays`），`Materials...` 照舊。每一頁最多六列，不再需要捲動。`--menu video-light|video-water|video-scaling|video-rays` 截到子頁。設定表、存檔格式、命令列的畫質參數與預設檔的內容都沒有變。

## 取捨

- 預設檔只有四級加 Custom，`Ultra` 等第 3 期真的有比 High 更精細的東西時再加；現在加只會和 High 一模一樣。
- 選了預設檔再改細項會變成 `Custom`，就算剛好和另一個預設檔一樣也會顯示那個預設檔，而不是記住「使用者選過什麼」；設定檔裡的 `graphics:` 那一行只是方便看，讀回時顯示的預設檔以細項為準。
- 內顯的判斷用 Vulkan 的卡別；沒有 Vulkan 的電腦第一次一律 `High`。
- `Shadows Off` 只是不畫陰影 pass，不處理「沒有圖」時 shader 讀什麼：第 3a 期留著原本的圖，第 4 期量到那要多用約 90 MB，改成留 Low 那張 1024 的小圖（切到 Off 時重做一次）。
- 陰影的級數只換圖的大小，不換細圖涵蓋的範圍與層數（`SunLight::plan()` 照大小算每個 texel 多大、偏移多少），所以低級數是同樣範圍內較模糊的影子，不是較近就消失的影子；第 4 期量過，不必縮放。
