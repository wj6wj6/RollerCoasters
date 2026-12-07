# ADR 0025：海中生物一次畫完、倒影只畫水面以上

日期：2026-12-06
狀態：採用

## 背景

RTX 5060 Laptop（NVIDIA 621.24、OpenGL 4.6、1475×900、Chase 在島上、Light+ 全開）的 F3：一幀 CPU 17.2 ms、GPU 15.5 ms，其中 Ocean 的 CPU 是 6.9 ms，目標是接近 120 fps（每幀 8.3 ms）。

- `OceanWorld::drawSeaLife()` 每次呼叫都用 `seaLife()` 重算約 2200 個方塊，再逐一 `glPushMatrix`、`glMultMatrixf`、`glBegin`…`glEnd`：每個方塊 24 個頂點、30 多個 GL 呼叫，一個 pass 約 8 萬個。倒影 pass 與主場景各畫一次。
- 倒影 pass 的光照 shader 本來就丟掉水面以下的像素（`LightingFrame::clipBelowY`），但海床（九成的頂點整塊在水面以下）與所有海中生物還是整個送進去，再一個個像素丟掉。

## 決策

- **海中生物一個 vertex buffer**：`OceanWorld::lifeVertices()` 在 CPU 把每個方塊的 8 個角乘上它的矩陣，每個面的法線乘上矩陣 3×3 的反轉置（就是 OpenGL 的 normal matrix 拿掉相機的旋轉；光照 shader 正是這樣還原世界座標的法線），寫成 24 個頂點（位置、法線、顏色、發光，32 bytes）。整批放進一個 `GL_STREAM_DRAW` vertex buffer，一次 `glDrawArrays(GL_QUADS)`；發光照舊進 texture unit 1 的 x（`glTexCoordPointer` 給 1 個分量，其餘自動是 0、0、1）。光照 shader 不變。
- **一幀只算一次**：`TrainView` 的每個 pass 都給這一幀的 `LightingFrame::time`（以前每次呼叫各自讀時鐘，倒影與主場景差幾毫秒）。時間沒變時，`OceanWorld` 重用頂點與 buffer。
- **倒影只畫水面以上**：`renderAdvancedFrame()` 在倒影 pass 把水面高度放進 `SceneCallbacks::clipBelowY`。`OceanWorld::draw()` 略過包圍盒整個在它以下的分塊（盒頂比最高的方塊高 2 單位；水草只左右擺動），海中生物只有最高的角高過它時才畫。以 0.25 秒間隔取樣四小時，只有鯨魚約 5 秒露出水面（最高約 7.7 單位），那幾幀照樣畫，所以倒影和全畫完全相同。島（`LandWorld`）整塊在水面以下的只有 2 塊、88 個頂點，所以不做。

## 為什麼不用 instancing

Vulkan 的 `VulkanSeaLife` 用 instancing。OpenGL 的光照 shader 是 GLSL 1.20，讀固定管線的 `gl_Vertex`、`gl_Normal` 等；改用 instancing 要另寫一支 vertex shader（每個 instance 的矩陣放 generic attribute），和光照的 fragment shader 連成另一支程式，`AdvancedLighting` 也要多管一組 uniform。CPU 轉頂點每幀約 0.3 ms（雲端量測機上 `seaLife()` 0.1 ms，轉頂點 0.2 ms），上傳約 1.7 MB，換來 shader 完全不動。如果以後這 0.3 ms 成了瓶頸，再改用 instancing。

## 量測

雲端沒有 GPU（Mesa llvmpipe 在 CPU 上做頂點與像素），只能看 CPU 端的相對變化；GPU 要在 Windows 用 `control-app.ps1 benchmark -Name island-chase` 量。

- 只畫海中生物、綁著光照 shader（160×100，每個 pass）：送出呼叫從 3.3–3.5 ms 降到 2.0–2.3 ms，GL 呼叫從約 8 萬個降到約 15 個。改後剩下的時間大多是 llvmpipe 在 CPU 上替 52,704 個頂點做頂點著色，在顯示卡上這是 GPU 的工作。
- 整個 `renderAdvancedFrame()`（1475×900 與 160×100）：倒影 pass 的 Ocean 從 21–24 ms 降到約 0.9 ms；主場景的 Ocean 在 llvmpipe 上仍約 22 ms，大多是海床分塊的頂點著色。

## 取捨

- 頂點在 CPU 上轉好，浮點捨入和 GPU 乘矩陣略有不同：`SeaParityCheck` 魚群那張新舊 OpenGL 有 12 個像素不同（2 個超過 2），其他四張完全相同；OpenGL 對 Vulkan 從 1351 變成 1353 個像素。
- 每幀上傳一次約 1.7 MB（52,704 個頂點 × 32 bytes）。
- `clipBelowY` 只能略過「整個」在水面以下的東西；以後要在倒影裡略過其他景物時，包圍盒要算進往上擺動的頂點。
- Vulkan 的倒影（`VulkanSea` 的反射 pass）仍然全畫，這次沒改。
