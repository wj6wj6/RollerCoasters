# ADR 0040：天空、海與後製的 uniform 只填一份

狀態：採用
日期：2026-12-26

## 背景

海與後製的 GLSL 從 ADR 0022 步驟 8a 起只有一份（`SeaGlsl`），背後的算式也只有一份（`SeaPlan`），但「哪個 uniform 填哪個數字」這張表仍然兩邊各寫一次：`PostEffects.cpp` 一次（外加約 200 行查 uniform 位置），`VulkanSea.cpp`、`VulkanSeaPost.cpp`、`VulkanSeaUnderwater.cpp` 一次。`PostEffects` 的 85 個 uniform 裡，65 個是兩邊都要填的數字（其餘是 sampler 與只有 OpenGL 有的畫風）。shader 加一個 uniform 要改兩邊，漏掉一邊只能靠 `SeaParityCheck` 的畫面差異發現。

## 決策

- 新的 `src/Render/Common/SeaUniforms.*`：`SeaGlsl` 的每支程式一個函式，兩個 renderer 都呼叫它。
- 函式經由小介面 `Setter`（`floats()`、`integer()`）寫數字。OpenGL 的實作是 `GlProgram`，Vulkan 的是 `VulkanSea::Block`（寫進 std140 的 uniform block，本來就有）。
- **兩邊真正不同的由呼叫的一邊傳進來**：陰影圖這一幀畫了沒、反射有沒有用光線追蹤（ADR 0037）、鏡像的圖畫了沒、SSAO 的強度（有間接光時較弱）、顯示卡能不能畫大於一個像素的點。
- `PostEffects::findUniforms()` 與 17 個存位置的 struct 拿掉：`GlProgram` 在 program 做好時把它的 uniform 全部查一次，之後依名稱找，每一幀不問驅動程式。
- 相機、天空與時間收成 `SeaUniforms::Frame`，`PostEffects::beginScene()` 記下來，後面各步不用再一路傳同樣的參數。
- **不在這裡的**：sampler（OpenGL 邊畫邊綁單元，Vulkan 由 descriptor set 指定圖）、Vulkan 的 `glProjectionMatrix` 與 `glModelViewMatrix`（OpenGL 自己管），以及只有 OpenGL 有的畫風 pass（`kStyleFragment`）。

## 驗證

- 新的 `SeaUniformsCheck`（不需顯卡）比對每個函式填的名稱、個數與 `SeaGlsl::port()` 列出的 uniform。需要它是因為現在漏填會兩邊一起錯，比畫面看不出來。
- 畫面：`SeaParityCheck`、`RayReflectionCheck`、`RideParityCheck`、`SceneryParityCheck` 的 `--save` 在 llvmpipe 與 lavapipe 上改前改後各跑一次，97 張圖逐位元組相同。這些檢查沒畫到的 `Reflect: Sky` 與畫風，暫時改 `SeaParityCheck` 打開後再比 132 張，也都相同。

## 取捨

- uniform 以名稱找，比直接用存好的位置多幾次字串比較；一幀一兩百次，和畫面的成本相比可以忽略。
- 名稱打錯時 OpenGL 只是略過（編譯器會丟掉沒用到的 uniform，分不出來），由 `SeaUniformsCheck` 抓。
