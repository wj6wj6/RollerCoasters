# ADR 0028：光照 shader 不再對不透明方塊用 discard

日期：2026-12-08
狀態：採用

## 背景

Light+ 全開時 OpenGL 版受 GPU 限制。`island-chase`（1475×900）一幀約 8.4 ms，其中 Scene 約 4.7 ms，主要是島嶼。解析度降到 1/4 像素時，Scene 降到約 2.5 ms，所以大部分成本在逐像素的光照：12 點 PCF 陰影（交界處再加粗圖 5 點）、材質與霧。

`AdvancedLighting` 的 fragment shader 開頭就有兩個 `discard`：

- `if (vWorldPos.y < uClipY) discard;`：倒影 pass 切掉水面以下。
- `if (texel.a < 0.5) discard;`：樹葉、植物的鏤空。

只要 shader 裡有 `discard`，顯示卡就不能在跑 shader 之前寫入深度。被前面方塊擋住的像素還是會先跑完整個光照，才在深度測試時丟掉。不透明的石頭、泥土、草地也因此一樣付了這個代價。

上限實驗：把兩個 `discard` 都拿掉（畫面不正確，只用來量），`island-chase` 從 8.47 ms 降到 5.70 ms（交替各 3 次，每次之間冷卻 25 秒）。

## 決策

- **倒影改用硬體裁切**：vertex shader 寫 `gl_ClipVertex = eyePos`，`begin()` 在 `clipBelowY` 有效時以當下的 modelview（鏡像後的相機）設 `glClipPlane(GL_CLIP_PLANE0, {0, 1, 0, -clipBelowY})` 並打開，`end()` 關掉。`uClipY` uniform 拿掉。
- **兩支 program**：同一份 GLSL 編兩次。`kCutout` 加 `#define CUTOUT`，保留鏤空的 `discard`；`kOpaque` 完全沒有 `discard`。兩支的 uniform 位置分開查（`Uniforms locate()`），`begin()` 與 `setTranslucent()` 兩支都設。預設綁 `kCutout`，所以任何經過光照 shader 畫的東西照舊正確。
- **哪些貼圖用 `kOpaque`**：`PixelArt::uploadInto()` 上傳時檢查有沒有 alpha 小於 128 的 texel（`solid()`），記下沒有的貼圖名稱（`uploadedSolid()`）。box-filter 的 mip level 與層間的濾波都只是平均，所以這種貼圖取樣出來的 alpha 不會低於 0.5，鏤空永遠不會丟掉它的像素，拿掉 `discard` 結果相同。換材質包時 `uploadInto()` 重新判斷；換 OpenGL context 時 `TrainView` 呼叫 `forgetUploads()` 清掉。
- **切換點**：`BlockMesh::setCutoutPrograms(cutout, opaque)` 由 `begin()`／`end()` 設定。`Arena::draw()` 只在目前綁的是 `cutout` 時，依每段的貼圖換成 `opaque` 或換回，畫完一定換回 `cutout`。陰影 pass（固定管線）與 `PostEffects` 自己的 program 不受影響。`drawSeeThrough()` 的兩次繪製都經過 `Arena::draw()`，所以內建的水與玻璃（alpha 都不低於 128，`BlockMeshCheck` 檢查）也換成 `kOpaque`；`setTranslucent()` 因此兩支 program 都要設，不能只設 `kCutout`。

## 實測

使用者筆電：RTX 5060 Laptop、驅動 621.47、Release、`island-chase` 600 幀。改前與改後交替執行，每次之間冷卻 25 秒。

| 批次 | 改前平均 | 改後平均 | Scene GPU | Ocean GPU |
| --- | --- | --- | --- | --- |
| A（2 次） | 8.40 ms | 7.49 ms | 4.67 → 3.74 | 1.32 → 0.71 |
| B（2 次，GPU 較熱） | 10.33 ms | 8.97 ms | 5.50 → 4.32 | 1.77 → 1.00 |

約快 11–14%。Land 只從約 3.85 降到 3.54 ms，因為島上大片樹葉（約四分之一 texel 是空的）和植物仍要用 `kCutout`。倒影與陰影 pass 沒有變化。

截圖比對（960×600：海邊倒影、森林、水下珊瑚）：森林與水下的差異和改前版本自己跑兩次的差異相同（約 160–470 個像素，都是隨時間動的魚、花瓣與乘客）；倒影場景多出約 300 個像素，集中在乘客邊緣與岸邊浪花，水中的倒影本身沒有差異。

## 取捨

- 也試過讓 `Arena` 先畫所有不透明貼圖、再畫有鏤空的（讓樹葉被地形擋住的像素提早被深度測試丟掉）。交替量測與只用兩支 program 相差不到 1%，在誤差內，所以沒有保留。
- 每次 `begin()` 要設兩支 program 的 uniform，一幀約多 90 次 `glUniform*`（倒影與主場景各一次 `begin()`），CPU 時間量不出差別。
- `gl_ClipVertex` 是相容 profile 的功能（GLSL 1.20）。若以後把光照 shader 改成 core profile，要改用 `gl_ClipDistance`。
- 經過光照 shader、但不走 `Arena::draw()` 的東西（列車、動物與風車等會動的景物）仍用 `kCutout`，結果正確但沒有省到。
- Vulkan 的 `sun.frag` 有同樣的兩個 `discard`，這次沒有改：這台機器沒有 `glslc`／`glslangValidator` 能重產 `SpirV.h`，Vulkan 預覽也還沒有 `--benchmark` 可以量。（Vulkan 搬遷步驟 10l 補上：`sun.frag` 另編沒有 `discard` 的變體，倒影的水下部分改由 `blocksSun.vert` 的 `gl_ClipDistance` 切掉，見 [ADR 0022](0022-vulkan-alongside-opengl.md)。）
