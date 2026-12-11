# ADR 0024：特殊材質與它們的反光

日期：2026-12-02
狀態：採用

## 背景

Light+ 之前所有東西都用同一套光照：漫射加上一個固定的 Blinn-Phong 高光。鋼軌、金塊、冰和石頭的差別只在貼圖顏色，看起來都是同一種塑膠。期末評分的「Really cool shaders」可以放一套讓材質各有自己反光的 shader，使用者也想要「特殊材質有特殊反光、各種材質有各種參數」。

限制：

- GL 路徑是相容模式的固定管線加 GLSL 1.20，方塊世界的頂點已壓成 44 bytes（ADR 0017、0018），不想為了一個標記把每個頂點變大。
- 同一張貼圖可能只有一部分是特殊材質：金礦只有金點是金，周圍是石頭；雪土只有上面的雪。
- 要能在選單調參數（方塊遊戲風，開關與滑桿），數值要存起來。
- Vulkan 遷移（ADR 0022）還沒做到光照，這次只動 GL 路徑。

## 決策

- **參數**（`Materials::Params`）：roughness、metallic、reflectance（F0 = 0.16 r²，0.5 是 4%）、clear coat、sparkle、iridescence、emissive。九種材質（Steel、Iron、Gold、Gem、Glass、Ice、Snow、Prismarine、Lava），各有預設值，`Materials::Table` 轉成兩個 `vec4` uniform 陣列，存在 `data/materials.txt`（`gold.roughness:0.16` 一行）。
- **標記**：畫的東西用 `glMultiTexCoord1f(GL_TEXTURE2, tag)` 把材質設成目前的屬性，shader 讀 `gl_MultiTexCoord2.x`。`tag = id + 0.25 × mask`，mask 選貼圖裡哪些像素是材質：全部、只有飽和的（礦點）、只有亮的（雪）、只有灰的（燈籠的鐵框）。方塊世界每段（貼圖）帶一個標記，`BlockMesh` 在換標記時設屬性，同一張貼圖、標記不同就分開畫；頂點仍是 44 bytes。鋼軌、墊板與礦車在 `TrackRenderer`、`TrainModel` 直接設。沒有標記（0）的東西照舊。
- **光照**（`AdvancedLighting`）：材質像素的太陽與月亮高光改用 GGX（Smith 遮蔽、Schlick Fresnel），金屬的 F0 取線性 albedo 的色相、拉到貼圖顏色的亮度（直接用貼圖顏色太淡，金映出藍天時遠看偏橄欖綠），只留 20% 漫射；有色的金屬映出的景物照它有多「有色」去掉飽和度（`materialMirrored()`），金映出的是金色，鋼與鐵仍映出藍天；clear coat 是第二層 roughness 0.05、F0 4% 的高光；sparkle 把表面切成每單位 12.8 格的小切面，各自雜湊一個法線，只在對準太陽時閃；iridescence 用薄膜干涉的近似色調乘上 Fresnel；emissive 乘上原本的發光項。
- **反射**，`Reflections` 三選一：
  - `Off`：只有高光。
  - `Sky`：在光照 shader 裡算反射方向，從 `materialSky()`（`MaterialOptics.h`，用 `SkyHorizon.h` 同一套天空漸層與太陽光暈，略去飽和度，地平線以下是地面色，粗糙時模糊成環境光）取色，乘上 Fresnel 與天光遮蔽。
  - `Screen`（預設）：光照 shader 把「反射進眼睛的比例」（rgb，已乘上 Fresnel、金屬色與霧）和天光、粗糙度（打包在負的 alpha 裡）寫進場景 FBO 的第二個 color target（RGBA16F，MRT），`PostEffects::applyMaterialReflections()` 在水面畫完之後跑一個全畫面 pass：用深度重建法線，沿反射方向做螢幕空間追蹤（同水面 SSR 的 `traceReflection`），粗糙的材質多追三條抖動的光線取平均（2026-12：[ADR 0031](0031-quarter-reflection-one-material-ray.md) 改成只追一條，粗糙度只淡向模糊的天空），沒打中退回 `materialSky()`，以 `GL_ONE, GL_ONE` 加到畫面上。
- `Screen` 只在有 HDR 後製時用；水下與俯視（正交）時退回 `Sky`；第二個 target 建不起來（FBO 不完整）時也退回 `Sky`。半透明的玻璃在第二個 target 寫 0（不追蹤它後面的東西），只映天空。
- 海面與島上的水在場景之後畫，畫的時候兩個 draw buffer 都開著：水的 shader 寫 `gl_FragColor`，會寫進每個 draw buffer，alpha 是 1（不是負的），所以被水蓋住的材質不會在水面上再加一次倒影。
- 下雨時，有材質追蹤的像素在場景 alpha 裡寫「不淋雨」，濕地反射 pass 略過它們（材質本身已因淋濕變光滑、也已追蹤一次），不會疊兩次 SSR。
- Clear coat 與底層一起追蹤一條光線，粗糙度按兩層各自的反射量加權，拉 `Clear Coat` 時連續變化。`Emissive` 只調材質自己的發光，旁邊燈籠照在它上面的暖光不變。
- 選單：`Lighting` →`Materials...`：`Materials` 開關、`Reflections` 循環、選材質、七個滑桿、`Reset`；離開畫面時有改過才存檔。命令列 `--materials off|sky|screen`、`--menu materials`。
- 平坦編輯島北邊放一排展示台（新增金塊、鐵塊、鑽石塊三種方塊），讓不開 Grand Tour 也看得到每種材質。

## 取捨

- 標記放在目前的屬性而不是頂點裡：不增加頂點大小、不用改 `Arena` 的格式，但同一張貼圖若有兩種材質就要多一次 draw call。現在只有展示台與少數方塊用到，影響很小。
- MRT 的第二個 target 讓整個場景 pass 多寫一張 RGBA16F，`Screen` 還多一次全畫面追蹤（粗糙時四條光線；ADR 0031 起一條）。只有材質像素會追蹤，其他像素一讀到 alpha 不是負的就結束。
- 螢幕空間追蹤看不到畫面外與被擋住的東西，所以鏡頭正對金塊時映出的主要是天空。這和水面 SSR 一樣，要做到完整需要 cube map 或光線追蹤。
- 天空顏色在兩個 shader 各算一次（同一段 GLSL），沒有做成 cube map；評分表的 Sky mapping 若之後做了 cube map，可以讓 `materialSky()` 改讀它。
- sparkle 的小切面是固定在世界座標的雜湊，鏡頭靜止時閃光也靜止；照真實的閃光是這樣，但截圖看不出「閃」，要移動才看得到。
- Vulkan 路徑沒有材質；遷移到光照那一步時要一起搬（參數表與 GLSL 都能直接用）。（2026-12：ADR 0022 步驟 10c 搬了映出天空的部分，GLSL 共用 `MaterialLighting.h`、`MaterialOptics.h`；步驟 10d 搬了 Screen 的螢幕空間反射：追蹤 pass 的 GLSL 在 `SeaGlsl`（`materials.frag`），何時追蹤是 `SeaPlan::materialsTraced()`。）
