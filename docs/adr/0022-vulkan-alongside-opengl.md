# ADR 0022：Vulkan 與 OpenGL 並存，逐步搬遷

日期：2026-11-30
狀態：採用

## 背景

畫面全部是 OpenGL：`src/` 約 1,200 個 GL 呼叫，其中約 500 個是固定管線（`glBegin`/`glEnd`、`glPushMatrix`、`glLightfv`），shader 是 GLSL 1.20。助教同意換圖形 API。在 Vulkan 與 WebGPU 之間選 Vulkan：文件與範例多、C API 穩定；WebGPU 的 C/C++ 標頭（Dawn、wgpu-native）仍常變動。

換 API 本身不會讓 Radeon 860M 變快：那裡的 10 fps 是陰影圖（約 22 ms）與地形（約 27 ms）的工作量，Vulkan 主要省的是 CPU 端驅動開銷。這次搬遷的目的是看得懂、控制得到 GPU 做的每一步。完整計畫與步驟見專案的「Vulkan 遷移計畫」文件。

## 決策

- **兩個 renderer 並存**：OpenGL 一直是預設，直到 Vulkan 的畫面追上；`--renderer opengl|vulkan` 選擇（`AppControl::Renderer`）。P3/P4 的功能隨時都能用 OpenGL 展示。
- **每一塊分兩拍搬**：先在 OpenGL 裡把那一塊改成自己算矩陣、頂點放 buffer、燈光寫在 shader（畫面不變），再讓 Vulkan 吃同一份頂點與矩陣。
- **Vulkan 1.3**：核心就有 dynamic rendering 與 synchronization2，不需要 `VkRenderPass`／`VkFramebuffer`，barrier 也簡單些。筆電的 RTX、GTX 1650 與 Radeon 860M 都支援。
- **第三方檔案**：
  - `include/vulkan-headers-1.4.341/`：[Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) tag `vulkan-sdk-1.4.341.0`，只取 C 標頭（`vk_platform.h`、`vulkan.h`、`vulkan_core.h`、`vulkan_win32.h`）與 `vk_video/`，不含 C++ 的 `.hpp`（約 20 MB，用不到）。Apache-2.0 或 MIT。
  - `include/volk-1.4.341/`：[volk](https://github.com/zeux/volk) 同一個 tag 的 `volk.h`、`volk.c`（MIT）。執行時才開啟 `vulkan-1.dll`／`libvulkan.so.1` 並查出每個函式，角色就像 OpenGL 的 glad；不連結 Vulkan loader，沒有 Vulkan 的電腦照樣能用 OpenGL 啟動。
  - 與 glad、GLFW 一樣分開建置，不套第一方的警告設定；`VK_NO_PROTOTYPES` 讓 `vulkan.h` 只宣告型別，函式都來自 volk。
- **選顯卡**：OpenGL 由驅動決定用哪張卡（`main.cpp` 匯出的 `NvOptimusEnablement` 只是請驅動用獨顯）；Vulkan 列出每張卡，由程式選。`VulkanProbe::chooseGpu()`：能畫圖、Vulkan 1.3 以上，獨顯優先於內顯、再優先於 CPU 繪製；同類比記憶體，再同就取先列出的。純函式，由 `VulkanProbeCheck` 測試。
- **步驟 0**（本 ADR 一起加入）：`--renderer vulkan` 只建立 instance、列出顯卡與會選哪張、validation layer 是否安裝，然後結束，不開視窗。
- **步驟 1：相機矩陣自己算**（仍是 OpenGL）：`MatrixMath.h` 的 `perspective`、`lookAt`、`ortho`、`translation`、`rotationX` 取代 `gluPerspective`、`gluLookAt`、`glOrtho`、`glRotatef`、`glTranslatef`；每種相機（`ArcBallCam::matrices()`、`FlyCam::matrices()`、`TrainView::cameraMatrices()` 的 Top、Train、Chase）產生一組 `CameraMatrices`，OpenGL 只用 `glMultMatrixf`／`glLoadMatrixf` 載入。Vulkan 沒有矩陣堆疊，矩陣必須是程式自己的資料；`vulkanFromOpenGL()` 先備好 Vulkan 的裁切空間（y 向下、深度 0..1）。讀回 GL 矩陣的地方（`Frustum::current()`、光影、編輯）先不動，數值和以前一樣；2D 介面的 `glOrtho` 留到搬介面的步驟 4。
- **步驟 2：第一個 Vulkan 畫面與 Renderer 切換**：`VulkanRenderer` 依序建立 instance（裝了 validation layer 就開，訊息經 debug messenger 印到 stderr 並計數）、surface（`glfwCreateWindowSurface`）、裝置與一個同時能畫和呈現的 queue（選卡沿用 `chooseGpu()`，但只算能呈現到這個視窗、有 `VK_KHR_swapchain` 的卡）、swapchain（`B8G8R8A8_UNORM`／`R8G8B8A8_UNORM`，不用 `_SRGB`，顏色與 OpenGL 視窗相同；FIFO 等同 vsync；張數為最少張數加一），每幀用 dynamic rendering 清成一個顏色，synchronization2 的 barrier 轉 layout（UNDEFINED → COLOR_ATTACHMENT_OPTIMAL → PRESENT_SRC）。一次只有一幀在跑：一個 fence、一個「取得影像」semaphore、每張 swapchain 影像一個「畫完」semaphore（呈現可能還握著上一張）。視窗大小改變、`VK_ERROR_OUT_OF_DATE_KHR` 或 `VK_SUBOPTIMAL_KHR` 時等裝置閒下來再重建 swapchain，最小化時不畫。`VulkanPreview` 用這個 renderer 開一個沒有 OpenGL context 的視窗（`GLFW_NO_API`），把 `AdvancedLighting::skyColor()` 的天空色隨時間清上去（48 秒過一天），標題顯示時刻、fps 與顯卡。
  - **切換像方塊遊戲的畫面設定**：Options > Lighting 的 `Renderer: OpenGL / Vulkan (Preview)`，選了立刻存進 `data/options.txt`（`renderer:vulkan`，`SavedOptions`；不認得的行原樣保留），下次啟動生效，選 Vulkan 時問要不要馬上重開（`main.cpp` 再啟動一份自己）。重開而不是當場換：OpenGL 的物件與 context 都在 `TrainWindow`／`TrainView` 裡，同一個行程裡關掉再開一份 OpenGL 視窗沒有測過（計時器等靜態狀態可能殘留），換新行程最單純。
  - **優先順序**：命令列 `--renderer` 先於存檔；`--doctor`、`--screenshot`、`--benchmark` 沒給 `--renderer` 時一律 OpenGL。`--renderer vulkan --doctor` 列出顯卡、開預覽畫 60 幀（中途縮小視窗一次）並回報 vulkan、vulkan window、vulkan resize、vulkan validation 四項；`--screenshot`／`--benchmark` 配 Vulkan 先拒絕。
  - **退回 OpenGL**：預覽按 Esc，或 Vulkan 啟動失敗（找不到 loader、沒有能用的卡、任何建立失敗），同一次執行就改開 OpenGL，存檔也改回 OpenGL；失敗時標題畫面先顯示原因。關掉預覽視窗則結束程式，設定保留。
- **步驟 3：多幀同時在跑（frames in flight）**：每一幀用自己的一組 command buffer、fence 與「取得影像」semaphore（`VulkanRenderer::Frame`），輪流使用；開始錄某一組之前只等**那一組**的 fence，所以 CPU 錄第 N+1 幀時 GPU 還能在畫第 N 幀。預設 2 幀，可選 1–3（`setFramesInFlight()`，換之前先等裝置閒下來）。「畫完」semaphore 仍是每張 swapchain 影像一個。fence 在確定會送出之後才 reset（acquire 回報 `OUT_OF_DATE` 時沒有送出，reset 過的 fence 沒人 signal，下一次等待就會卡到逾時）。
  - **量時間**：每組兩個 timestamp query（都在 color attachment output 階段，第一個和清畫面一樣等影像可用，所以不含等螢幕的時間），等到那一組的 fence 之後才讀，不會卡住；另外記錄 CPU 等 fence（GPU 落後）與等 acquire（螢幕落後）的時間。預覽標題顯示這些數字。
  - **示範用的負載**：預覽裡 1／2／3 切幀數，C 讓 CPU 每幀忙 8 ms，G 讓 GPU 每幀約忙 0／4／8／16 ms，V 切 vsync（FIFO ↔ MAILBOX，沒有就 IMMEDIATE；換 present mode 要重做 swapchain）。負載經 `VulkanRenderer::Workload` 交給 `drawFrame()`：
    - CPU 的忙碌放在**等完 fence、acquire 之後，錄製之前**，代表要用到這一幀自己資源的工作（填它的 buffer、錄 command）。第一版把它放在 `drawFrame()` 之前，等於「遊戲更新」：那種工作不碰這一幀的資源，1 幀在跑時也能跟 GPU 重疊，結果 Windows 上 1 幀與 2 幀 fps 幾乎一樣（RTX 143／140、AMD 123／120），量不出差別。
    - GPU 負載是多清整張畫面幾次（每次之間 write-after-write barrier），次數每幀依 timestamp 往目標毫秒數調（`VulkanPreview::tuneClears`）。量到的是幾幀前那一幀的時間，所以要除以**那一幀**的清除次數（`Info::gpuClears`）算出一次清除多久，而不是現在的次數，否則剛按 G 時會拿 0 次的時間配上 20 次，兩幀內衝到 5 萬次；每幀最多變成 2 倍或一半。因為一次清除在 RTX 上不到 0.01 ms、在 lavapipe 上要好幾倍，固定次數在不同卡上差太多。
  - `--renderer vulkan --doctor` 多一項 `vulkan frames in flight`：CPU 6 ms、GPU 約 6 ms、關 vsync，1 幀與 2 幀在跑各畫 120 幀，取後半（清除次數已穩定）的 fps 比較。理論上 1 幀約 12 ms 一幀、2 幀約 6 ms 一幀。
  - **同步檢查**：validation layer 有 `VK_EXT_validation_features` 時一併開啟 synchronization validation。它找到步驟 2 的一個錯：轉成 `PRESENT_SRC_KHR` 的 barrier 目的階段是 `NONE`，layout 轉換因此沒有排在「畫完」semaphore 之前（`SYNC-HAZARD-PRESENT-AFTER-WRITE`）；改成 color attachment output 階段。
- **步驟 4：介面（第一個用 shader 畫的東西）**，照「兩拍」搬：
  - **OpenGL 先改**：`ui::triangles()` 把 `Gui` 的 quads 變成頂點（每個 quad 兩個三角形、6 個 `ui::Vertex`：像素位置、atlas 座標、4 個位元組的顏色，共 20 bytes），`Gui::projection()` 給出原本 `glOrtho` 的矩陣。`GuiGl` 不再用 `glBegin`／`glVertex`，改成把一幀的頂點放進 vertex buffer（`GL_STREAM_DRAW`）一次畫完，用一個 GLSL 1.20 的小 shader（atlas 乘上頂點顏色，等於 `GL_MODULATE`），矩陣是 uniform。頂點仍經 `glVertexPointer` 等固定屬性傳入，和 `BlockMesh` 一樣，不和其他程式留著的 client array 衝突。新舊兩版在 llvmpipe 上逐像素相同（差 0）。
  - **Vulkan 再接**：`VulkanGui` 吃同一份頂點與矩陣（經 `vulkanFromOpenGL` 翻成 y 向下）。atlas 經 staging buffer 複製進顯卡記憶體的 image（`UNDEFINED → TRANSFER_DST → SHADER_READ_ONLY` 兩個 barrier），nearest sampler；descriptor set 指向它；矩陣用 64 bytes 的 push constant；pipeline 一次定好 shader、頂點格式（`R32G32_SFLOAT`×2、`R8G8B8A8_UNORM`）、alpha 混色、動態 viewport／scissor 與 dynamic rendering 的顏色格式。每個在跑的幀有自己的 vertex buffer（host visible、一直 map 著），等過那一幀的 fence 才寫：步驟 3 的規則用在資料上。`VulkanRenderer::Overlay` 讓它在清畫面的同一個 rendering 裡畫。
  - **預覽多了設定畫面**：左上角是數字（像方塊遊戲的除錯畫面），下面是按鈕：`Frames in Flight`、`VSync`、`CPU Work 8 ms`、`GPU Work`、`Back to OpenGL`，和按鍵做一樣的事；F1 隱藏。滑鼠經 `GlfwInput` 進 `Gui`，座標換成 framebuffer 像素。
  - **讀回畫面**：swapchain 允許時多要 `TRANSFER_SRC` 用途，`captureNext()` 讓下一幀多錄一段複製到 host 可讀的 buffer（再一個 buffer barrier 給 `HOST_READ`），送出後等那一幀的 fence 再讀。檢查用它比對，之後 Vulkan 的 `--screenshot` 也會用到。
- **步驟 5：方塊地形**，一樣「兩拍」，範圍是島上的方塊與植物和基本燈光（Lighting 關掉時的三盞方向光）；水、玻璃、會動的東西、太陽、陰影與霧是之後的步驟：
  - **OpenGL 先改**：`BlockMesh::Arena::draw()` 在固定管線的燈光是簡單的那種（`GL_LIGHTING` 開、`GL_COLOR_MATERIAL` 是 ambient + diffuse、最多三盞方向光、沒有 specular／emission、單面）時，改用自己的 GLSL 1.20 shader：`BlockMesh::fixedLights()` 從 OpenGL 的狀態讀出燈光，方向用 modelview 的反矩陣換回世界座標，每個頂點算 `顏色 × (ambient + Σ diffuse·max(0, n·L))`，和固定管線一樣逐頂點、夾在 0–1。位置用 `ftransform()`，深度與固定管線完全一樣，其他 pass 的 `GL_EQUAL`／`GL_LEQUAL` 才不會閃。有別的 shader（Lighting 開著的光照 shader）或燈光不是那種時照舊。新舊兩版在 llvmpipe 上逐像素相同。
  - **不經 OpenGL 拿到網格**：`LandWorld::takePacked()` 用和平常一樣的建置執行緒，把每個分塊的頂點打包好交出來（貼圖用 `LandTextures` 的編號），不需要 GL context；`PixelArt::mipmaps()` 算出和 OpenGL 一樣的 mip 層。
  - **深度緩衝**：`VulkanRenderer` 隨 swapchain 建一張深度 image（`D32_SFLOAT`，沒有就 `X8_D24`、`D16`），每幀一個 barrier 轉成 depth attachment、清成 1.0、畫完不保存（`DONT_CARE`）。同時在跑的幀共用它：同一個 queue 上前一幀的深度測試排在下一幀的清除之前，barrier 的來源與目的都是 early／late fragment tests。介面的 pipeline 也要寫明深度格式（但不測深度）。
  - **`VulkanTerrain`**：整座島的頂點經 staging buffer 一次搬進只有顯卡能讀的記憶體（`DEVICE_LOCAL`），之後再一個 buffer barrier 給 vertex input。Vulkan 沒有 `GL_QUADS`，所以另有一個共用的 index buffer（`0 1 2 0 2 3, 4 5 6 4 6 7…`），每次畫用 `vertexOffset` 從那一段的第一個頂點開始。每幀的矩陣與燈光放在 uniform buffer（std140，每個在跑的幀一個，set 0），貼圖一張一個 descriptor set（set 1，nearest 放大縮小、linear mip，側面貼圖垂直方向 clamp）。畫之前用 `Frustum` 剔掉看不到的分塊，依貼圖排序，每段一個 `vkCmdDrawIndexed`。shader 是 `src/shaders/blocks.*`，和 OpenGL 那個算一樣的東西。
  - **預覽多了島**：建島時顯示 `Building the island NN%`（每幀只花幾毫秒收建好的分塊，視窗不卡），建好後相機像方塊遊戲的標題畫面一樣慢慢繞著島轉（兩分鐘一圈），左上角多一行分塊數、draw call 數與頂點大小。`--doctor` 多一項 `vulkan island`。
- **步驟 6：軌道與列車**，一樣「兩拍」，範圍是軌道（枕木、墊板與道釘、鋼軌）、列車（礦車、連結器、熔爐車、乘客）與基本燈光；陰影、熔爐的發光、材質包的貼圖是之後的步驟：
  - **OpenGL 先改**：`TrainModel` 原本用 `glPushMatrix`／`glRotatef`／`glTranslatef` 一層層疊出每個部件（車廂、乘客的腿、身體、頭、手臂）的位置。改成 `TrainModel::parts()` 自己算：每個部件是一筆資料（共用頂點裡的哪一段、哪張貼圖、顏色、是不是外層半透明皮膚、發光多少、自己的 model 矩陣），矩陣用 `MatrixMath.h` 新加的 `rotation`／`translate`／`rotate`（和 `glRotatef`、`glTranslatef` 乘在右邊一樣）算出。`draw()` 只剩逐筆 `glMultMatrixf(part.model)` 再畫。新舊兩版在 llvmpipe 上三個鏡頭只差 2、2、1 個像素（浮點捨入）。`TrainModel::vertices()`、`pictures()` 不需要 GL context；`TrackMesh::triangles()` 把枕木與墊板的 `GL_QUADS`、鋼軌的 `GL_QUAD_STRIP` 變成一份三角形 index（木頭在前、鐵在後），`trackWoodPixels()`／`trackIronPixels()` 給出內建的兩張貼圖。
  - **push constants**：每個部件的矩陣與顏色（64 + 16 + 16 = 96 bytes，Vulkan 保證至少 128）用 `vkCmdPushConstants` 直接錄進 command buffer，緊接著那個部件的 `vkCmdDrawIndexed`。列車動了不必改任何 buffer，也就沒有「這一幀的 buffer GPU 還在讀嗎」的問題；兩個 shader 階段都讀（vertex 讀矩陣與顏色，fragment 讀是否鏤空），range 寫兩個階段。
  - **`VulkanRide`**：列車的頂點只上傳一次（`DEVICE_LOCAL`），每個部件用自己的 `vertexOffset` 畫一段，共用的 quad index（`0 1 2 0 2 3…`）同步驟 5。軌道的網格在控制點改變時（`setTrack()`）先等裝置閒下來再換新的 buffer：舊的可能還有在跑的幀在讀。貼圖：白色（沒有貼圖的部件，例如連結器）、木、鐵（有 mip 層、repeat，和 `TrackRenderer` 一樣 nearest、mip 間線性）、列車的 9 張（一層、clamp）。法線用 `mat3(model)` 轉到世界座標再正規化，燈光公式和方塊相同；外層皮膚 `alpha <= 0.5` 時 `discard`（`GL_ALPHA_TEST` 的對應）。共用的工具（`deviceBuffer`、`uploadImages`、`FrameData`）從 `VulkanTerrain` 搬到 `VulkanResources`。
  - **預覽多了 Grand Tour**：和程式裡 Grand Tour 按鈕一樣的軌道（B-spline），列車從上岸處出發，依弧長以程式的速度（每秒 54 單位）繞行；T 或 `Camera` 按鈕在繞島與跟車（Train 鏡頭：前車上方往前看、略往下）之間切換，R 或 `Ride` 隱藏／顯示軌道與列車，左上角多一行 draw call 數與部件數。`--doctor` 多一項 `vulkan ride`。
- **步驟 7：太陽光與陰影**（Lighting 開），一樣「兩拍」，範圍是太陽與月亮的光、天空與地面的環境光、往地平線的霧、兩層 shadow map（12 點 PCF 軟邊）、葉子透光、方塊的自發光；雨與濕地面、水下的焦散、頭燈、水與玻璃是之後的步驟：
  - **OpenGL 先改**：`AdvancedLighting::prepare()` 裡的算式（太陽與月亮的方向與顏色、環境光、霧色、兩張圖的光源相機與 bias、粗圖何時重畫、頭燈）搬到不碰 OpenGL 的 `SunLight::plan()`，結果是一份 `SunLight::Plan`；`AdvancedLighting` 只剩 GL 的部分（framebuffer、shader、上傳 uniform）。新舊兩版在 llvmpipe 上三個時刻都是 0 像素差。列車包圍球（粗圖要不要畫列車）也從 `TrainViewEffects` 搬到 `TrainModel::shadowSphere()`，兩邊共用。
  - **畫面之前的 pass**：`VulkanRenderer::Overlay` 多一個 `prepare(commands, frame)`，在主畫面的 `vkCmdBeginRendering` 之前呼叫，`VulkanSun` 在這裡畫陰影圖：每張圖自己一次只有深度的 rendering（OpenGL 的 shadow framebuffer 加 `glDrawBuffer(GL_NONE)`）。
  - **兩個 barrier**：寫之前「讀之後寫」（前一幀的 fragment shader 可能還在讀，舊內容不要，從 `UNDEFINED` 轉成 depth attachment），寫完「寫之後讀」（early／late fragment tests 的寫入，給 fragment shader 取樣，轉成 `SHADER_READ_ONLY_OPTIMAL`）。兩張圖各只有一張 image，在跑的幀共用，順序靠這兩個 barrier；粗圖不重畫的幀什麼都不做，一直留在可讀的 layout。
  - **深度格式與 bias**：先找能當深度 attachment、能取樣、最好能線性過濾的格式，依序 `X8_D24`（和 OpenGL 的 `GL_DEPTH_COMPONENT24` 一樣，`glPolygonOffset(1.5, 4)` 的常數項才是同樣的量）、`D32_SFLOAT`、`D16`；pipeline 的 `depthBias` 用同樣的 slope 1.5、constant 4。光源矩陣只把深度從 -1..1 改成 0..1，**不翻 y**：shader 用 `SunLight` 給 OpenGL 算的查表矩陣，OpenGL 的第一列在 y = -1，Vulkan 不翻時第一列也在 y = -1，同一個矩陣就找得到。
  - **比較用的 sampler**：`compareEnable` + `LESS_OR_EQUAL`、線性過濾、`CLAMP_TO_BORDER` + 白色邊框，就是 OpenGL 的 `GL_COMPARE_REF_TO_TEXTURE` + `GL_LEQUAL`：`texture(sampler2DShadow, vec3(uv, 深度))` 回傳 0–1，硬體已經混了四個 texel；shader 再取 12 點螺旋（粗圖 5 點），交界與粗圖邊緣淡入淡出，和 OpenGL 的同一段 GLSL。
  - **descriptor set 2**：太陽這一幀的資料（std140 的 `SunData`，每個在跑的幀一份）與兩張圖，`VulkanTerrain`、`VulkanRide` 的 pipeline layout 加上它；Lighting 是 Sun 時改用 `blocksSun.vert`／`modelsSun.vert` 與共用的 `sun.frag`，否則照舊用步驟 5、6 的 pipeline。
  - **投影的物體**：`VulkanSun::Caster` 介面，`VulkanTerrain` 畫方塊（不畫植物，葉子的洞照 alpha 切掉，和 OpenGL 陰影 pass 開著 alpha test 一樣），用光源的 `Frustum` 剔掉看不到的分塊；`VulkanRide` 畫軌道與列車（沒有 fragment shader，跳過皮膚外層），每個部件的「光源 clip × model」在 CPU 先乘好放進 push constant。粗圖只在 `SunLight` 說要重畫時才畫，列車只在影子超出細圖時才畫進粗圖。
  - **預覽**：預設 Lighting: Sun，L 或 `Lighting` 按鈕切回 Basic（步驟 5、6 的固定燈光），P 或 `Time Passes` 讓時間停下來（太陽不動時粗圖就不再重畫，左上角的次數可以看出來；但列車在遠處跑、影子超出細圖時，粗圖照 OpenGL 的規則跟著列車重畫，R 藏起列車才停）。景物的 key 含「島已上傳」與「軌道顯示中」，島到了或按 R 時粗圖會重畫。`--doctor` 多一項 `vulkan sun`（顯存不夠、沒有粗圖時也算通過）。
  - **量時間**：每幀改成四個 timestamp：`prepare()`（陰影圖）前後各一個（`TOP_OF_PIPE` 到 `LATE_FRAGMENT_TESTS`，陰影圖不等螢幕，可能在影像可用之前就畫；終點不能用 `ALL_COMMANDS`，它包含 color attachment output，會等 acquire 的 semaphore；`prepare()` 回傳有沒有錄指令，沒有時兩個都打在 `TOP_OF_PIPE`、`shadowMs` 算 0，不會把等前一幀的時間算進來），主畫面前後各一個（照舊在 color attachment output）。`gpuMs` 是兩段相加，`shadowMs` 是陰影圖那段，預覽左上角 sun 那行顯示它。
- **Shader 編譯：SPIR-V 先編好放進 repo**：GLSL 原始碼在 `src/shaders/`（`gui.vert`、`gui.frag`），`pwsh -File scripts/check.ps1 -Stage shaders` 用 `glslc` 或 `glslangValidator` 編成 SPIR-V，寫進 `src/shaders/SpirV.h`（`uint32_t` 陣列，旁邊記下每個原始碼的 SHA-256）。建置不需要 shader 編譯器（Windows 筆電沒裝 Vulkan SDK，`tools.json` 也就不加 `glslc`）；`-Stage quick` 的一致性檢查在原始碼改了而 `SpirV.h` 沒重產時失敗。改 shader 的人要有 `glslc`（Vulkan SDK）或 `glslangValidator`（Arch／Ubuntu 的 glslang 套件）；兩者都不開最佳化，換一個編譯器重產時才不會多出無關的差異。

## 驗證

- Linux CI 安裝 `libvulkan1` 與 `mesa-vulkan-drivers`（lavapipe，用 CPU 跑的 Vulkan 1.4），`VulkanProbeCheck --require-loader` 真的建立 instance 並選到卡。
- 步驟 2：Linux CI 另裝 `vulkan-validationlayers` 與 X11 標頭，`tests/linux` 以 X11 建置 GLFW，`VulkanPreviewCheck --require-validation`（CI 以 `-DROLLERCOASTERS_REQUIRE_VALIDATION=ON` 打開）在 Xvfb 上用 lavapipe 真的開預覽視窗畫 40 幀、中途縮小一次，要求 swapchain 重建、與視窗實際大小相同、validation 0 個錯誤。Arch 筆電（GTX 1650、Radeon Renoir 的 RADV）在真的螢幕上也跑過。步驟 3 起這個檢查另外以 1 與 3 幀在跑、加上 CPU／GPU 負載、關 vsync 各跑一次，synchronization validation 也要 0 錯誤；`--require-timestamps`（`tests/linux` 一律帶）要求量到 GPU 時間。lavapipe 在送出或呈現時就同步畫完，看不出多幀重疊的效果，那要在實機的 `--doctor` 看。`SavedOptionsCheck` 測 `data/options.txt` 的讀寫。
- 步驟 4：`GuiParityCheck` 把一個放了各種元件的畫面分別用 OpenGL（llvmpipe，`glReadPixels`）與 Vulkan（lavapipe，`captureNext()`）畫在同一個顏色上，逐像素比對（容許混色捨入差 2，實際是 0）；`VulkanPreviewCheck` 要求每幀都畫了設定畫面並讀回第 5 幀。兩者都在 validation layer 下 0 錯誤。
- 步驟 5：`TerrainParityCheck` 用平坦的小島，固定相機，比兩件事：OpenGL 固定管線 vs OpenGL shader（llvmpipe，差 0），以及 OpenGL vs Vulkan（lavapipe），容許 0.5% 的像素差超過 2（實際約 0.06%，都在遠處草的透明邊：兩個驅動在 mip 與 alpha 測試的邊界取樣略不同）。`VulkanPreviewCheck` 多一段：3 幀在跑、建好島後畫 12 幀，要有分塊畫出來、讀回的畫面下半部有島、validation 0 錯誤。
- 步驟 6：`RideParityCheck` 用一圈 8 個控制點、上下起伏的小軌道，從列車旁的相機在兩個時刻（列車位置與乘客動作不同）各畫一次 OpenGL（`TrackRenderer::draw`、`TrainModel::draw`）與 Vulkan（`VulkanRide`），容許 0.5% 的像素差超過 2（實際 8 與 3 個像素，約 0.003%）；同時檢查 `rotate()` 等於 `glRotatef` 的矩陣、軌道的三角形蓋到每個 quad、每個部件都是整數個 quad 且貼圖存在。`VulkanPreviewCheck` 多一段：關掉島、從跟車鏡頭畫 12 幀，軌道與每個部件都畫了（draw call = 2 + 部件數）、讀回的畫面中下方有軌道、validation 0 錯誤。
- 步驟 7：`SunParityCheck` 用平坦小島、一圈小軌道與列車，從列車旁的相機在 9:00 與 17:00 各畫一次 OpenGL（`AdvancedLighting`，雨、水、頭燈關掉）與 Vulkan（`VulkanSun`），容許 1% 的像素差超過 2（實際 23 與 20 個像素，約 0.007%）；Vulkan 再畫一次 9:00 不開陰影，有陰影的要有 1/50 以上的像素比較暗（實際約 5%），證明真的讀了陰影圖；細圖每幀畫、粗圖兩個時刻各畫一次；不需顯卡的部分檢查 `SunLight::plan()`（細圖中心在 focus、粗圖在太陽轉動或景物改變時才重畫、水下沒有霧而 `begin()` 換成水面上的 frame 時霧回來）與 `sun.frag` 裡的 `SkyHorizon.h` GLSL 和原檔一字不差。`VulkanPreviewCheck` 的島那段改成 Sun（陰影圖有畫、validation 0 錯誤），跟車那段用 Basic（不畫陰影圖）。
- Windows CI 的 runner 不一定有 Vulkan loader；沒有時 `VulkanProbeCheck` 只檢查選卡邏輯。實機（RTX + Radeon 860M 筆電）以 `RollerCoasters --renderer vulkan` 手動確認。

## 取捨

- 兩套 renderer 並存期間，改畫面的功能可能要改兩處；搬完一塊就以 OpenGL 版為參考截圖比對，追平後再決定是否移除 OpenGL。
- 只取 C 標頭，日後若想用 Vulkan-Hpp 要另外加入。
