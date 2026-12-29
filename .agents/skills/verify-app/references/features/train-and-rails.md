# 列車與軌道外觀

## Auto Ride 開場

- 套用 Classic Faithful 32x - java-snapshot，分別以 Vulkan High 與 OpenGL High 從標題選 Auto Ride。比對 smoke 的 show-rebuild 截圖和連續播放。
- 用 Classic Faithful 32x 執行 `smoke -Only story-garden`，比較 Vulkan High 與 OpenGL High。觀察沙灘進村到櫻花林，遠處燈籠先暗、沿線逐盞亮起，花從草地原位展開，雞朝小光轉身，蜜蜂靠近再讓開車頭。兩個後端跳到同一時間，花、燈、雞與蜜蜂位置應一致。一般遊玩維持花開和亮燈，地形原有的烘焙光照不隨燈光變化。
- 以 story-rails 截圖對照連續播放，小光由第一段枕木上方升起，兩粒金光從它落向左右鋼軌後向外散開。開場字幕應為 One small light lit the way home.，不遮住小光。
- 用 `smoke -Only rail-assembly` 比對兩個後端。演出時間 0.9 應能看到橋兩側的枕木以不同角度和高低散落，連同鐵件緩慢轉正，左右鋼軌稍後分段接上。用 J、L 回到同一位置，散落與拼合順序應一致。確認車底軌道完整，金色光點向兩側散開。到 3.5 樹林已轉亮，6.1 軌道完整、色彩正常。演出時間隨車速推進。
- 重新開始應重現相同次序。中途結束演出或載入自訂軌道，確認沒有缺軌或殘留調色。遠距粗略陰影與光追仍使用完整軌道。

## 有什麼

- 方塊遊戲的礦車列車：燃燒中的熔爐礦車在前，後面五節礦車，每節沿軌道各自轉向；每節坐一位玩家（遊戲裡的比例與坐姿），動作依軌道變化；材質包的玩家外觀、礦車與熔爐都會套用。
- 方塊風的鐵軌與枕木，枕木依弧長等距擺放；三種樣條（Linear、Cardinal、B-spline）。
- 鐵軌依自適應細分取樣（`Track` > `Adaptive`，預設開）：彎道切得細、直線只用幾段；關掉時回到每段固定 48 點。`Track` > `Samples` 在最上層畫出取樣（青色中心線、黃色橫線、紅點），`Track` 畫面與 F3 寫出取樣數與固定取樣的點數。
- `Ride` > `Smooth Train`（預設關）：礦車、熔爐與乘客以 Catmull-Clark 細分曲面變圓滑，`Level` 是細分 1–3 次，`Cage` 在最上層畫出控制網格（黃）與細分後的網格線（青，看起來最大的一、兩節車）；`Ride` 畫面寫出三角形數。

## 怎麼到達

`Grand Tour` 或任一軌道；World 或 Chase 相機看得最清楚。

## 怎麼用 CLI 驅動

用 `smoke -Only track-rails` 驗證日照、紅樹林逆光（OpenGL 與 Vulkan）、黃昏與近景。在 Classic Faithful 32x - java-snapshot 下確認深棕木條與中性灰鋼軌，反光不應抹掉軌頭和側邊的明暗差。另用 `-BuiltIn` 測回退。

- 成功：`smoke -Only cameras-chase`；看列車細節可用 `screenshot -Name train-close -AppArgs '--camera','chase','--u','30'`；鋼軌、墊板與道釘近看：`smoke -Only track-rails-close`。
- 夜晚的車燈：`screenshot -Name train-night -AppArgs '--camera','chase','--time','22'`。
- 枕木間距與快取網格由 `TrackSpacingCheck` 測試；樣條沒有 CLI 參數，要在選單 `Track` 的 `Spline` 切換。
- 自適應細分對照：`screenshot -Name samples-adaptive -AppArgs '--camera','world','--samples','on'` 與 `screenshot -Name samples-fixed -AppArgs '--camera','world','--samples','on','--adaptive','off'`；取樣規則由 `TrackSubdivisionCheck` 測試，`--benchmark` 報告寫出取樣數；`Track` 畫面的開關與點數一行：`screenshot -Name menu-track -AppArgs '--menu','track'`。
- 圓滑列車：`smoke -Only track-smooth-train`（OpenGL 與 Vulkan）；各級對照用 `screenshot -Name smooth-1 -AppArgs '--camera','chase','--smooth-train','1'`（`off`、`1`、`2`、`3`，加 `'--cage','on'` 看控制網格）；選單：`screenshot -Name menu-ride -AppArgs '--menu','ride'`。細分規則由 `SubdivisionSurfaceCheck` 測試，兩種 renderer 由 `RideParityCheck` 比對。
- 軌道網格只在控制點移動或樣條改變時重算：Edit 拖曳控制點、`Spline` 切換、Undo／Redo、載入軌道後，鐵軌與枕木要立刻跟著變，不能停在舊形狀。

## 容易騙過檢查的假象

- 直線段上各節礦車不會互相穿插，彎道才看得出來，所以要多換幾個 `--u`。
- 靜止的截圖看不出行駛中的晃動變形。

## 手動檢查

- World 相機下，列車是熔爐礦車加五節礦車，轉彎時各節各自轉向、不互相穿插；礦車是鐵製外框、內側較亮、有鐵地板，熔爐礦車的爐口朝前、夜晚發亮。
- 礦車和鋼軌的比例像方塊遊戲：礦車比兩條鋼軌的外緣略寬、坐在鋼軌上方，不會看起來比軌道窄小；鋼軌是細的鐵條，近看（`Train` 相機）有軌頭、細的軌腰與較寬的軌底，只有軌頭頂面是亮的磨痕；每塊枕木上兩條鋼軌底下都有鐵墊板與兩顆錯開的道釘，墊板和道釘不浮空、不穿過鋼軌。
- 每節一位玩家，坐在礦車地板上、雙腳往前，大小與方塊世界相符（頭約半格）；手與身體不穿過車壁；平路時雙手向前伸過車緣、偶爾轉頭或揮手，爬坡時往上看，下坡時多數人高舉雙手並後仰（少數人仍扶著車緣），彎道時身體往外側傾，動作隨軌道平順變化，不會突然跳動。套用 Classic Faithful 32x 時每位乘客是不同的玩家外觀（帽子、外套等外層也顯示），舊版材質包用 steve；切回 Built-in 時回到內建的五種外觀。
- 行駛或靜止時，駕駛室與綠衣服乘客都不會晃動變形；夜晚車頭燈與尾燈會發亮。
- `Track` > `Samples: ON`：直線上的黃色橫線稀疏、彎道密集；切 `Adaptive: OFF` 後變成處處一樣密，`Track` 畫面下方的點數變成固定取樣的數字；切回 ON 鐵軌立刻變回自適應，且兩種下鐵軌看起來一樣平順（Chase 相機在急彎處比對）。Linear 樣條下直線段只有轉角兩側的點，鐵軌在轉角不歪斜。
- `Smooth Train: ON`：礦車的稜角與桶緣變圓、熔爐是圓角方塊、乘客的頭與手腳變圓，臉、衣服與礦車的圖留在原本的面上；乘客仍坐在礦車裡、大小不變，動作照舊；`Level` 1 → 3 稜角越來越細，三角形數每級四倍；影子跟著變圓。按 `Level` 或 `Cage` 會一起打開 `Smooth Train`；關掉後立刻回到方塊外形，`Cage` 的線也消失。Train 相機不畫列車，也不畫 `Cage`。
- `Grand Tour` 用三種 spline 各跑一圈：軌道沒有銳角的急彎或髮夾彎（岩山往東北出海、火山口上方的轉彎都是平順的大弧線）。

## Cinematic Ride

用 Classic Faithful 32x 跑 `smoke -Only show-fracture`，比較兩個後端。石拱由撞點向兩側錯開崩解，較輕的草葉稍後翻捲，中央保留列車通道。連續看 40–44 秒，巨龍應不停下、不噴火，回跳時石拱完整復原。

用 `--tour-at 19` 看山頂減速與俯衝，用 `--tour-at 58` 看跨越軌道參數零點時車頭與後車連接是否連續。一般 Grand Tour 的 Arc Length 開關和車速照舊。完整操作見 [啟動與選單](startup-and-panel.md)。
