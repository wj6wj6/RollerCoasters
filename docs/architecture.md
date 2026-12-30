# 架構與資料流

本文件說明模組責任、事件與資料流，以及跨模組必須維持的約定。
各景物的尺寸、配色與擺放規則寫在對應函式的註解裡，不在此重複；操作方式見 [README](../README.md)。

```mermaid
flowchart LR
    Main[main] --> Control[AppControl / 命令列、軌道檔檢查、畫面判讀、PNG]
    Main -->|--renderer vulkan --doctor| Probe[VulkanProbe / 經 volk 找 Vulkan、列出並選顯卡]
    Main -->|--renderer vulkan --doctor| Preview[VulkanPreview / 沒有 OpenGL 的預覽視窗，doctor 的 Vulkan 檢查]
    Window -->|Renderer: Vulkan| VkGame[VulkanGame / 遊戲視窗的 Vulkan：renderer、介面、玩的那座島]
    VkGame --> VkRenderer[VulkanRenderer / instance、裝置、swapchain，每幀清成天空色]
    VkGame --> VkGui[VulkanGui / 用 Vulkan 畫 Gui 的設定畫面]
    VkGame --> VkScene[VulkanScene / 世界的各塊：島、軌道、太陽、海，每幀照相機與設定接好、排好順序]
    View -->|drawVulkan：Frame、介面| VkGame
    Preview --> VkRenderer
    Preview --> VkGui
    Preview --> VkScene
    VkGui -->|Overlay| VkRenderer
    VkScene --> VkTerrain[VulkanTerrain / 用 Vulkan 畫方塊島]
    VkTerrain -->|Overlay| VkRenderer
    VkTerrain -->|takePacked| Land
    VkScene --> VkRide[VulkanRide / 用 Vulkan 畫軌道與列車]
    VkRide -->|Overlay| VkRenderer
    VkRide -->|triangles| Rails
    VkRide -->|parts| Train
    VkScene --> VkSun[VulkanSun / 太陽光、兩張陰影圖、set 2]
    VkSun -->|Overlay prepare| VkRenderer
    VkSun -->|plan| SunPlan[SunLight / 太陽、天空、霧與陰影圖相機的算式]
    VkTerrain -->|Caster| VkSun
    VkRide -->|Caster| VkSun
    VkSun -->|加速結構，每幀重建| VkRays[VulkanRays / 光線追蹤的場景]
    VkTerrain -->|島上植被與開場花園的頂點| VkPlants[VulkanPlantRays / 風吹後的花草]
    VkPlants -->|島上植被更新形狀| VkRays
    VkPlants -->|當幀花園頂點| VkTerrain
    VkTerrain -->|動態花草和其他動態景物各自建形狀| VkRays
    VkSun -->|畫場景前| VkRayLight[VulkanRayLight / 光線追蹤的間接光]
    VkSun -->|細圖每幀、粗圖重畫後更新| VkTiles[VulkanShadowTiles / 陰影圖每一格的最近與最遠]
    VkSea -->|時間停住、相機不動| VkAverage[VulkanAverage / 很多張的平均]
    VkTerrain --> VkSets[VulkanDrawSets / 每幀的矩陣與燈光、貼圖的 descriptor set 與 pipeline layout]
    VkRide --> VkSets
    VkSets --> VkRes[VulkanResources / 上傳 buffer 與貼圖、pipeline]
    VkScene --> VkSea[VulkanSea / 天空與海面：HDR、反射、折射複本、色調映射；水下的光柱、霧、氣泡]
    VkSea -->|Overlay prepare + record| VkRenderer
    VkRenderer -->|查詢 Vulkan 擴充與裝置支援| VkDlss[VulkanDlss / NGX 超解析度或 DLAA]
    VkSea -->|HDR、深度、每幀相機| VkDlss
    VkDlss -->|無抖動相機、深度、運動向量| VkFG[VulkanFrameGeneration / Streamline DLSS-G]
    VkRenderer -->|無介面的色調映射結果與獨立介面| VkFG
    VkRenderer -->|設定倍率減一，依裝置上限限制生成幀數| VkFG
    VkFG -->|Reflex 與交換鏈影像取得、呈現| VkSync[FgSync / 遊戲專用 Vulkan 同步層]
    VkFG -->|NGX 影像轉換與緩衝區寫入| VkSync
    VkSync -->|每張影像獨立的呈現 semaphore| VkDisplay[螢幕]
    VkRide -->|列車部件的前後矩陣| VkDlss
    VkTerrain -->|動態頂點與植被風擺時間| VkDlss
    VkDlss -->|視窗大小的 HDR，交給色調映射| VkSea
    VkTerrain -->|Drawer| VkSea
    VkRide -->|Drawer| VkSea
    VkSea -->|setPass| VkSun
    VkSea -->|port，僅特化海面片段著色器| SeaGlsl[SeaGlsl / 海的 GLSL，OpenGL 原文與轉成 Vulkan 的]
    VkSun -->|sun.frag 由它產生| SunGlsl[SunGlsl / 太陽光的 GLSL，OpenGL 與 Vulkan 同一份]
    VkSea --> SeaPlan[SeaPlan / 海面網格、岸邊距離場、水色與曝光、光柱圖與微粒的算式]
    VkSea -->|Block| SeaUniforms[SeaUniforms / 天空、海與後製的 uniform 各填什麼，OpenGL 與 Vulkan 同一份]
    SeaUniforms --> SeaPlan
    WaterEye[鏡頭位置與海平面] --> Grade[SeaUniforms::Frame::underwaterGrade]
    Grade -->|曝光、飽和度與暗角| WaterComposite[OpenGL 與 Vulkan 最終合成]
    Grade -->|一致的暗角| StylePass[OpenGL 風格化後製]
    VkSea -->|bubbleSources| Ocean
    VkScene --> VkSeaFloor[VulkanTerrain 第二份 / 海床，帶海的貼圖]
    VkSeaFloor -->|takePacked、pictures| Ocean
    VkSeaFloor -->|Caster| VkSun
    VkSeaFloor -->|Drawer| VkSea
    VkScene --> VkLife[VulkanSeaLife / 海中生物，instancing 每張圖一個 draw]
    VkLife -->|seaLife、材質包與演出圖集| Ocean
    VkLife -->|Drawer| VkSea
    VkLife --> VkSets
    VkLife -->|海中生物的前後矩陣| VkDlss
    VkRenderer --> Probe
    Main --> Saved[SavedOptions / data/options.txt：選用的 renderer 與 Video Settings]
    Menu --> Saved
    Script[scripts/control-app.ps1] -->|--doctor / --screenshot| Main
    Main -->|applyOptions| Window
    Menu -->|Auto Ride 或 Cinematic 啟動自動運鏡| Window
    Menu -->|Light the Archipelago| Journey[JourneyPlay / 點亮群島的按鍵、鏡頭與存檔]
    Window -->|每幀 advance、按鍵與滑鼠先給它| Journey
    Journey -->|手動駕駛、P 自動調速、車上左鍵鋪軌續行| JGame[JourneyGame / 車速、小光、大燈與找到的地方]
    Journey -->|每幀的時代與天氣 setEraLook、漣漪| VkScene
    Journey -->|每幀一份 View| JHud[JourneyHud / 說明、儀表、地圖、懷錶與世界裡的光]
    Journey --> JScene[ExpeditionCutscene / 開場、重逢、終章的時間、鏡頭與換軌道]
    JScene -->|lead、place、時代與聲部| JGame
    Window -->|F9、--test-mode、--test-steps| JTest[JourneyTestMode / 測試面板有哪些按鈕、按了哪一個]
    Menu -->|Test Mode| JTest
    JTest -->|按下的 Item，JourneyEvents.cpp 執行| Journey
    Journey -->|人在哪裡 setBody| JGame
    Journey --> Player[PlayerController / 走路、滑翔、游泳、潛水]
    JNet -->|railBlocks：實心的鐵軌| Player
    JTrain[TrainModel / 車廂的盒子、人的姿勢] -->|carBoxes| Player
    Isles -->|方塊；RealmRails::keepsSeaOut 說哪裡是乾的| Player
    Journey --> Drone[DroneBuilder / 無人機訊號、帳本、叫車]
    Drone --> JNet
    Drone -->|叫車與上車時移動列車| JGame
    JGame -->|遠征：旅人、藍圖、閘門、懷錶、票券| JPuzzles[ExpeditionPuzzles / 能鋪什麼、收集了什麼]
    JGame -->|遠征：手做到幾分、哪節車在哪裡| JHands[HandWorks / 機關、卡住的車、道岔]
    Journey -->|按住 E：JourneyWorks.cpp| JGame
    JHands --> JPlaces[WorkPlaces / 機關、側線與閘門在哪裡]
    JRoute -->|關著的地方與扳過去的側線 Points| JNet
    Journey -->|每幀的部件與盒子| JShapes[MachineShapes / 扳桿、閘門、橋與三節車的形狀]
    JShapes --> JPlaces
    Journey -->|每幀的部件| JRelics[RelicShapes / 六樣找得到的東西與大鐘]
    JRelics -->|Part，走列車的路| VkRide
    JPuzzles -->|relicPlace 與 Echoes 記得鐘聲| JRelics
    JShapes -->|Part 與 CarBox，走列車的路| VkRide
    JGame -->|遠征：列車到站、橋修好| JEra[EraLayer / 七個區域的時代與五座舊橋]
    JGame --> JRoute[RailRoute / 列車在軌道網上走的路]
    JGame --> JNet[RailNetwork / 錨點與軌道段組成的網]
    JRoute --> JNet
    JRoute -->|列車前後一段的控制點| Track
    JNet -->|地面與建築| Isles[Archipelago / 6,400 單位的海與七個區域，遠近五級]
    Journey -->|挖開與放回軌道的淨空、時代與斷橋的遮罩| Isles
    Isles --> Land
    VkScene -->|選鏡頭附近的小塊| Isles
    Isles -->|斷橋狀態、RealmRails 取樣與 keepsSeaOut| SeaPlan
    SeaPlan -->|玻璃隧道及大廳的範圍、鏡頭是否在裡面| VkSun
    VkSun -->|同一幀的乾燥範圍交給海面、光柱與霧| VkSea
    VkScene -->|串流：放上與放掉小塊| VkTerrain
    JGame -->|照亮的地方| JWake[JourneyWake / 整張地圖醒了多少的一張圖]
    JGame -->|Wake：那張圖與亮著的圓| SeaPlan
    Journey -->|車速、亮度、鏡頭到列車的距離與方向| JSound[JourneySound / 即時合成的配樂、車輪與鐘聲]
    Journey -->|播放時間| Sound
    Sound -->|以實際秒數取樣| JSound
    Window -->|世界顯示後的播放時間| Pace[TourShow::advance / 坡度與慣性、彎前緩煞、入水與觀賞區減速]
    Window -->|顯示中、行駛中且未靜音的展示| Sound[TourAudio / 立體聲播放執行緒]
    SparksOpening -->|煙火時刻、顏色與半徑決定海灣補光與霧色| SunPlan
    Sound -->|以實際秒數取樣| Score[TourScore / 入水環境聲交疊、樂句與事件音效]
    Pace -->|珊瑚礁入口| Dive[SunLight / 啟用入水鏡頭]
    Dive -->|相機相對水面高度| Lens[SeaUniforms / 合成時折射場景與光暈]
    Score -->|elapsedAt 換算事件時刻| Pace
    SparksOpening -->|tourShell 提供每發煙火的綻放時刻| Score
    Window -->|J 或 L 依播放時間前後移動五秒| Pace
    Window -->|跳轉或 K 恢復後依新位置清空舊緩衝| AudioSeek[TourAudio / Player]
    Pace -->|elapsedAt 對應畫面時間| AudioSeek
    Pace -->|反查演出位置| Show[TourShow / 弧長查表、演出事件、日照與視角]
    Story[TourStory / 帶路的光、顏色、字幕] -->|得到顏色、熄滅與亮起的時刻| Score
    Show -->|到站後四秒| Curtain[TrainWindow / 海灣淡出與五色片尾]
    Story -->|五種光色| Curtain
    Show --> Story
    Story -->|storyLight 取樣光點離開時的位置| SparksOpening[TourSparks / 光點落在兩軌後向外散開]
    Story -->|字幕| Window
    Story -->|位置、贈色情境與熄滅時機| SunPlan
    SunPlan -->|小光位置與顏色，材質漫反射及高光| SunGlsl
    SunPlan -->|小光隨波面法線反射| SeaUniforms
    Story -->|小光開場路徑| Garden[LandWorld Scene.prepareGarden / 花和燈籠依距離排定時間]
    Garden -->|保留地景原始頂點與貼圖| Movers[LandWorld movingPacked / 花開、亮燈、動物轉向]
    Story -->|當下光球位置| Movers
    Mud[LandPlants / 同高度泥地與軌道淨空] -->|四方向可走距離| Frogs[Mobs / 轉向、慢走、起跳與落地]
    Pace -->|實際車程秒數| Frogs
    Frogs -->|位移與四肢姿勢| Movers
    Movers --> Land
    Movers --> VkScene
    Show -->|trainU| Track
    Show -->|石拱飛行姿勢與翼膜輪廓| DragonDepth[TourShow::dragonShadow]
    DragonDepth -->|OpenGL 近景陰影| GLWing[TrainView::drawUnderwater]
    DragonDepth -->|Vulkan 近景陰影，單次繪製| VKWing[VulkanSeaLife::recordShadow]
    Show -->|timeOfDay| Settings
    Show -->|開場車位與演出時間| Opening[TrackOpening / 枕木與鋼軌繪製範圍]
    Opening --> Rails
    Opening --> VkRide
    Rails -->|依索引計算軌道區段包圍盒| Spans[TrackSpans]
    Spans -->|各視角獨立剔除並合併相鄰可見範圍| VkRide
    Show -->|awakening 經 SunLight 還原曝光與飽和度| SeaPlan
    Show -->|車頭與追車的 FOV、取景時機| View
    Show -->|framing 僅在自動運鏡混合完畢後調整珊瑚礁和煙火視線| Cameras
    Show -->|chaseWeight 依演出時間決定鏡頭位置| Window
    Window -->|chaseBlend、F5 接手或 F6 恢復自動| View
    Window -->|showClock| Ocean
    Window -->|Frame.show| VkScene
    VkScene -->|演出時間| VkLife
    Main --> Window[TrainWindow / GLFW 視窗與主迴圈]
    View -->|每幀結束| ViewControl[TrainViewControl / 讀回畫面、回報、關閉視窗]
    ViewControl --> Control
    Window --> View[TrainView / OpenGL 畫布]
    Window --> Track[CTrack / 控制點與 trainU]
    Window --> Menu[GameMenu / Esc 選單、快捷欄、按鍵提示]
    Menu --> Callbacks
    Menu --> Settings
    Menu --> Gui
    Glfw[GLFW 視窗事件 / 鍵盤、滑鼠、焦點] -->|GlfwInput| Input
    Window -->|每輪：等輸入、timer 或幀期限（Windows 短等待用高解析計時器）| Loop[PlatformLoop / platform:: timer 與事件迴圈]
    Window -->|下一幀何時可畫：Max FPS| Pacer[FramePacer / 幀率上限]
    Menu -->|Video Settings > Max FPS：setMaxFps| Pacer
    Window --> Callbacks[CallBacks / UI 動作]
    Window --> Settings[SceneSettings / 控制項的值]
    Settings --> Graphics[GraphicsSettings / Video Settings 的預設檔與細項]
    Graphics -->|級數| RenderPlan[RenderPlan / 每一級畫多少：陰影圖的邊長、水面倒影、水下光柱步數、SSAO 點數、粒子比例、雲、Render Scale]
    View -->|setShadowSizes| RenderPlan
    VkScene -->|setShadowSizes| RenderPlan
    View -->|setWaterDetail| RenderPlan
    VkScene -->|setWaterDetail| RenderPlan
    View -->|setEffectDetail| RenderPlan
    VkScene -->|setEffectDetail| RenderPlan
    Saved --> Graphics
    Callbacks --> Settings
    View --> Settings
    Callbacks --> Track
    View --> Track
    View --> Rails[TrackRenderer / 鐵軌、枕木與弧長表，快取在 vertex buffer]
    Rails --> Track
    Rails --> Sampling[TrackSampling / 鐵軌取樣點：自適應細分或固定等分]
    Sampling --> Track
    View --> Train[TrainModel / 熔爐礦車與礦車、會依軌道反應的玩家乘客]
    Train --> Track
    Train --> Subdivision[SubdivisionSurface / Catmull-Clark 細分曲面：圓滑的列車]
    View -->|沒有相機要的滑鼠鍵盤事件；進行中的編輯最先| Editor[PointEditor / 控制點的選取與編輯、Fly 建造、狀態文字]
    Editor -->|SceneView：設定、軌道、上一步| View
    Editor -->|上一幀的相機、Fly 的位置| Cameras
    View -->|選的相機、Train 與 Chase 的拖曳| Cameras[SceneCameras / 五個相機、這一幀的矩陣、上一幀的相機]
    Cameras -->|SceneView：設定、軌道、演出、哪裡有方塊| View
    Editor --> Gizmo[TransformGizmo / 控制點移動把手]
    Editor -->|點選| Points
    View --> Points[ControlPointShape / 控制點的形狀資料、沿視線點選]
    View --> Classic[ClassicFrame / Lighting 關的地平線、平面陰影與平面海：數字與規則]
    VkRide -->|地平線、平面陰影| Classic
    Editor --> Aids
    View --> Aids[EditOverlay / 把手、取樣點、準心換成介面的三角形]
    Gizmo --> Aids
    Aids -->|Gui::shapes，壓在選單下| Gui
    Editor --> Insert[TrackInsert / 在點擊的軌道位置新增、刪除控制點]
    Insert --> Track
    Callbacks --> History[TrackHistory / 控制點的上一步與下一步]
    Editor --> History
    History --> Track
    Editor --> Keys[EditKeys / 按鍵對應的編輯指令]
    Keys --> Binds[KeyBinds / 可自訂的按鍵、data/keybinds.txt]
    Menu -->|Controls 畫面改鍵、快捷欄與 P、[ ]、F1| Binds
    View -->|Fly 的 F／Home| Binds
    Cameras -->|Look Ahead| Binds
    Binds -->|applyTo：飛行與調速鍵| Fly
    Input[InputEvent / 自己的滑鼠鍵盤事件 Input.H] -->|先給 GameMenu，沒用到再 handleInput| View
    Cameras --> Camera[ArcBallCam / World 相機與手勢平滑]
    Cameras --> Fly[FlyCam / 觀察者自由相機]
    Window -->|Auto Ride 的 Slot 5 接續上一幀視角| Cameras
    Window -->|Fly 期間僅傳遞飛行輸入，演出時鐘照常| View
    View -->|flyEvent，演出期間停用編輯與丟石| Fly
    Cameras --> Head[HeadLook / Train 視角轉頭]
    Cameras --> Chase[ChaseRig / Chase 相機取景與平滑跟隨]
    Chase -.->|避開方塊：solidAt| Land
    Camera -->|進入 Fly 時的視角| Fly
    Camera --> Timer[platform:: timer]
    Loop --> Timer
    Timer --> Camera
    Fly -->|按住按鍵時| Timer
    Timer --> Fly
    Wheel[Windows 滾輪訊息 / 視窗程序 subclass，僅 Windows] -->|原始位移| Camera
    Wheel -->|Fly 模式| Fly
    Wheel -->|Train 模式的觸控板捲動| Head
    Touchpad[TouchpadGestures / Raw Input + Direct Manipulation，僅 Windows] --> TwoFinger[TwoFingerGesture / 兩指濾波]
    TwoFinger -->|移動 + 縮放比例| Camera
    Touchpad -->|Fly 模式| Fly
    Touchpad -->|Train 模式| Head
    Touchpad -->|Update 計時| Timer
    Track <-->|readPoints / writePoints| File[使用者軌道文字檔]
    Menu -->|Load Track / Save Track 清單| Folders[Folders / TrackFiles 清單、檔名檢查、用檔案總管開資料夾]
    Callbacks -->|Open Pack Folder| Folders
    Drop[拖進視窗的檔案 / GLFW drop callback] -->|GameMenu::dropped| Menu
    Menu -->|copyInto：.txt 進 TrackFiles、材質包進 texturepacks| Folders
    View --> GL[GLAD / OpenGL / GLU]
    View --> Land[LandWorld / 方塊島嶼與木棧橋]
    View --> Ocean[OceanWorld / 海床、海底景物與生物：生物一個 vertex buffer、一次畫]
    Land -->|主場景與倒影：CullSolidBacks，陰影：兩面| BlockMesh[BlockMesh / 分塊 mesh 的 vertex buffer]
    Lighting -->|setCutoutPrograms：沒有鏤空的貼圖改用不含 discard 的 program| BlockMesh
    BlockMesh -->|uploadedSolid：貼圖有沒有鏤空| PixelArtMod[PixelArt / 程序貼圖、上傳時記下沒有鏤空的貼圖]
    Ocean -->|主場景與倒影：CullSolidBacks，陰影：兩面| BlockMesh
    View --> Effects[TrainViewEffects / 讀取光影設定]
    View --> Gui[Ui/Gui / 自己畫的方塊遊戲風介面：按鈕、滑桿、清單、像素字型]
    Gui --> Atlas[Ui/UiAtlas + PixelFont / 程式畫的字型與元件貼圖]
    Gui -->|triangles + projection| GuiGl[Ui/GuiGl / 以 OpenGL 畫出]
    Gui -->|同一份頂點與矩陣| VkGui
    Effects --> Frame[renderAdvancedFrame]
    Frame --> Lighting[AdvancedLighting / 兩層 shadow map、逐像素光照、頭燈]
    Frame -->|setStampFarTrain、setBakeCloudShadows；cascade 2 只畫列車| Lighting
    Frame -->|drawTrainShadow：遠處列車蓋印在粗陰影上| View
    Lighting -->|plan| SunPlan
    Frame --> Post[PostEffects / 天空、水面、雨、SSAO、Bloom、色調映射]
    Lighting -->|uniform 陣列| Materials[Materials / 每種材質的粗糙度、金屬度、F0、clear coat、閃光、薄膜、發光；data/materials.txt]
    Lighting -->|第二個 color target：反射強度、粗糙度、天光| Post
    Optics[MaterialOptics.h / 材質映出的天空、打包與解包] --> Lighting
    MatLight[MaterialLighting.h / 材質的 GGX、閃光、薄膜] --> Lighting
    Optics --> Post
    Post -->|GlProgram| SeaUniforms
    Post --> Surface[WaterSurface / 高度圖 3D 貼圖、波動方程 ping-pong FBO]
    Surface --> Waves[WaterWaves / 波浪模式、高度圖載入與疊加、波動方程網格、列車與雨的擾動]
    Effects -->|stirWater：列車尾流、雨滴；V／B 換模式、丟石頭| Surface
    Post -->|海岸線 SDF 貼圖| Shape
    Frame -->|drawGround / drawUnderwater / drawObjects / drawSurfaceWater；倒影帶 clipBelowY| View
    Window -->|drawNow：beginFrame、Swap、endFrame| Perf[PerfStats / 每幀各階段與各景物的 CPU、GPU 毫秒]
    Frame -->|PerfScope：Shadow maps、Ray tracing、Reflection、Scene、Post effects| Perf
    View -->|PerfScope：Setup、Overlay、Land、Track、Train…| Perf
    Perf -->|GL timestamp query，三幀後讀回| PerfGpu[PerfGpu]
    VkRenderer -->|步驟 10j：每段的 timestamp，fence 之後 gpuTimes| Perf
    Menu -->|F3| PerfOverlay[PerfOverlay / 效能畫面與時間圖]
    PerfOverlay --> Perf
    ViewControl -->|--benchmark：報告| Perf
    View -->|worldReady：未建好前畫載入畫面| Loading[載入畫面 / 泥土背景、階段文字、進度條]
    Land -->|背景執行緒：生成網格、切塊 mesh| LandWorker[LandWorld::buildScene / LandBuild.h 的步驟、LandMesh.h 的面]
    LandWorker -->|prepare：每幀約 30 ms 編 display list| Land
    Ocean -->|TNT 礦車共用側板配置與車身貼圖| Train
    Ocean -->|背景執行緒：生成網格、mesh 與魚的路線| OceanWorker[OceanWorld::Build::run / SeaBuild.h 的步驟、SeaMesh.h 的面]
    OceanWorker -->|從挖通後的海床取樣洞底、洞口與岩壁| Cave[Reef.cave / CaveLayout]
    Cave -->|觀景廊、晶簇與碎礦落點| Ocean
    OceanWorker -->|prepare：編 display list| Ocean
    LandWorker <-->|讀／寫 data/saves/*.world| Save[WorldSave / 世界存檔]
    OceanWorker <-->|讀／寫| Save
    Land --> LandTex[LandTextures / 島嶼方塊與植物貼圖]
    Show -->|展示秒數與 railPoint 列車位置| Land
    Land -->|由櫻花葉底面與軌道取樣，依橫風和分批揚花軌跡預算落地時間| Petals[Moving / 櫻花軌跡與落地時間]
    Petals -->|movingPacked 依演出時間重建雙面像素花瓣| Land
    Land -->|movingPacked 車距反應與日常動作| Mobs[Mobs / 陸地動物模型與皮膚]
    LandWorker -->|依軌道距離、地表、熔岩高度與淨空選定覓食位置| Wildlife[Extras.foragers]
    Wildlife --> Mobs
    Mobs -->|共用頂點與貼圖批次| BlockMesh
    Land --> Cull[Frustum / 分塊視錐剔除]
    Land --> Shape[WorldShape / 世界尺寸與海岸線]
    Land --> Flow[WaterFlow / 水流擴散]
    Land -->|rideSamples| Ocean
    Ocean --> Shape
    Ocean --> Cull
    LandTex --> Pixel[PixelArt / 程序貼圖]
    Ocean --> Pixel
    Callbacks -->|World 畫面的材質包清單| Packs[TexturePack / 資料夾或 zip 材質包]
    Packs --> Zip[ZipArchive / zip 目錄與 DEFLATE 解碼]
    Packs -->|setTexturePack| Land
    Packs -->|entityPicture：entity 資料夾的動物圖| Mobs
    Packs -->|setTexturePack| Ocean
    Packs -->|entityPicture：fish、turtle 的圖| Ocean
    Ocean --> Creatures[SeaCreatures / 魚、海龜、魷魚與海豚照方塊遊戲的模型與貼圖配置]
    Packs -->|setTexturePack：Vulkan 的島、海床、軌道與列車的圖（步驟 10i）| VkPacked[VulkanScene / Vulkan 畫的世界]
    PackFiles[texturepacks/ 裡的材質包] --> Packs
    Callbacks -->|Grand Tour| Ocean
```

## 模組責任

`src/` 依用途分資料夾：

| 資料夾 | 內容 |
|---|---|
| `App/` | 程式進入點、視窗、畫面（`TrainView*`）、選單、設定、命令列 |
| `Edit/` | 按鍵、控制點編輯與復原、把手、相機 |
| `Track/` | 軌道、鐵軌、列車、Grand Tour 的路線、時間表、演出（Auto Ride）與音效 |
| `World/` | 島、海床、生物、水流、貼圖與材質包 |
| `Render/Common/` | 兩個 renderer 共用：矩陣、太陽、海、材質、畫質級數、方塊 mesh（`BlockMesh` 的頂點格式兩邊都用，`Arena` 是 OpenGL 的） |
| `Render/OpenGL/`、`Render/Vulkan/` | 只屬於其中一個 renderer |
| `Render/shaders/` | Vulkan 的 GLSL 與 `SpirV.h` |
| `Perf/` | F3 與 `--benchmark` 的計時 |
| `Ui/`、`Utilities/` | 介面元件；相機、輸入與平台層 |

除了 `Ui/`、`Utilities/` 與 `shaders/`，標頭只寫檔名（`#include "LandWorld.h"`），搜尋路徑在 `src/IncludeFolders.cmake`，所以檔名在整個 `src/` 不能重複。

| 路徑 | 職責 |
|---|---|
| `src/Track/TourShow.h/.cpp` | Grand Tour 的 0–124 演出座標。列車在 120 到站，之後四秒軌道位置固定，演出時鐘繼續驅動煙火、片尾與音訊淡出。實際車程依行駛時間積分，不強制在 120 秒內完成。TourShow.cpp 以展示 B 樣條取樣，依弧長、坡度、慣性與入水阻力建立累積行駛時間表，依演出節點內插後，以對稱 Hann 窗平滑累積弧長，再反查軌道參數。以水平弦向變化找出急彎，在彎心前後兩秒內重新分配時間。展示車頭與追車混合的車頭端共用相同視角，取前後切線加權預看出口，依轉向輕微側傾。首次建立 60 Hz 的演出位置表，再依實際弧長與高差積分速度平方，平地巡航每秒 40 單位，水下 33，珊瑚礁限速 24。彎道和生物區限速，逆向限制煞車、正向限制加速，最後平順接回煙火與停車。累積行駛時間表供播放與實際秒數跳轉共用，鏡頭與事件讀取同一演出位置。TrainWindow 單獨管理展示時間，負值代表平常模式。軌道參數跨 62 後回繞，原本的行車步進不變。OpenGL 和 Vulkan 都將演出時間交給 OceanWorld::seaLife，在原有方塊批次內生成火山粒子、依列車路徑偏移的 TNT 支線與礦車、礦坑煙塵與飛石、從樹冠俯衝、撞碎石拱後沿等速水平圓弧切線掠過的雙足黑龍、沿出林路徑依序揚起的落葉、撞擊後的石拱碎片、巨鯨、碎裂晶礦、隧道晶簇和煙火。 |
| `src/Track/GrandTour.h/.cpp` | 展示軌道的控制點與三種樣條取樣；島與海底都沿它挖出淨空。 |
| `src/Track/TourScenes.h/.cpp` | Auto Ride 的演出（namespace `TourShow`），每個函式把某一刻的方塊加進海中生物的清單。礦車、石拱、巨鯨、隧道與水晶廳在 `TourScenes.cpp`，黑龍在 `TourDragon.cpp`，粒子在 `TourSparks.cpp`，觀景廊在 `TourGallery.cpp`，圖集在 `TourAtlas.cpp`。 |
| `src/Track/TourStory.h/.cpp` | Auto Ride 的故事：帶路的光、五種顏色與得到的時刻、字幕、黑龍的回程。光的位置依「沿軌道往前多遠」決定，所以快慢都在畫面同一處，離開軌道後沿海灣的曲線飛；全部由演出位置算出，跳轉不影響。顏色表也是煙火的顏色表，煙火的時刻與位置由 `tourShell()`（`TourSparks.cpp`）給，兩邊不會對不上。`TrainWindow::drawCaption()` 畫字幕，`TourScore.cpp` 用 elapsedAt 把場景樂句排入實際播放時間，按區塊合成琴聲、和聲和立體聲反射，並依同一份時刻加音，熄燈時配樂平滑降至七成並在復光時回到原音量。 |
| `src/Track/RailNetwork.h/.cpp` | 點亮群島的軌道網：錨點（`Anchor`，最多四條軌道）與軌道段（`Edge`，一條不變的 B-spline `Rails` 的其中一截）。`plan()` 從任何錨點或軌道中段（`Spot`）算出到一個落點或另一處軌道的一段：平面上是「彎、直、彎」，彎由大到小試；高度貼地或離海面固定高度，守住坡度，跨過別的軌道時從上方過，擋到建築時說明原因與位置。`add()` 把中段切開成岔路，`removeEdge()`／`removeAnchor()` 拆除並把切開的接回去，舊鐵道拆不掉；`state()`／`restore()` 給復原與重做，`save()`／`load()` 寫成文字。地面由 `Land` 的兩個函式給，不認得地圖。`RailNetworkCheck` 測試。見 [ADR 0045](adr/0045-archipelago-in-pieces.md)。 |
| `src/Track/RailRoute.h/.cpp` | 列車在軌道網上走的路：身後 110、前方 520 單位的軌道段排成一條，交給 `CTrack`。前方的岔路（`fork()`）用 `choose()` 選，沒選過就走最直的，記得上次選的；倒車退回岔口前可以重選；`turnRound()` 原地調頭；軌道改了以後找回列車原本的位置。 |
| `src/Track/JourneyGame.h/.cpp` | 點亮群島的規則，不需視窗：鋪、拆、復原與重做（列車壓著的軌道不能動）；坡度決定車速，車速決定小光亮度，光照到海燈、流進附近的大燈（`Beacon`），經過有名字的地方就算找到（`Find`）；`save()`／`load()` 把整趟與軌道網寫成文字；油門分段（`faster()`／`slower()`）、滑行（`coast()`）、用蒸汽衝刺（`rush()`）與汽笛（`whistle()`）；遠征裡列車停在旅人的車站，讓他上車（`reunitingFor()` 的秒數決定礦車與人的動作），一人一節車；`Body` 是人在列車、步行、游泳或滑翔，下車時地方、燈與醒來的地跟著人走，沒有人的列車煞車停住，只有 `rollIn()` 叫得動；開到軌道盡頭油門回到停，軌道網改變時（`changed()`）從不替玩家開車；`setTowns()`、`setCars()`、`fillSteam()`、`mend()`、`breakUp()` 給測試面板；`step()` 說下一件該做的事，`wake()` 給畫面哪裡亮著，`hour()` 給天亮；`place()` 只移動列車，其他都不變。`JourneyCheck` 測試。 |
| `src/Track/ExpeditionPuzzles.h/.cpp` | 遠征的收集與謎題，不需視窗：五位旅人的藍圖（`Blueprints`）與加總後的能力（`abilities()`）、沙盒、兩座潮汐閘門（`TideGate`，吃 `WaterWaves::Drop`）、懷錶與限時景色、天氣、票券與剪貼簿、六樣找得到的東西（`Relic`）、大鐘響過之後的人影（`Echoes`）；`Progress` 全部存讀。`JourneyGame::setExpedition()` 才會用到，`allowed()` 依它決定能鋪什麼。 |
| `src/World/WorkPlaces.h/.cpp`、`RealmWorks.cpp` | 用手做的東西在哪裡：五處機關的扳手與擋住的地方、三個調車場的側線與道岔、它們的方塊佔多大。`RealmWorks.cpp` 放不會動的方塊（小屋、橋墩、閥室、號誌樓、岩柱、道岔旁的木板，與第一個號誌前不長樹的草地）。見 [ADR 0048](adr/0048-hand-works-coupled-train.md)。 |
| `src/Track/HandWorks.h/.cpp` | 那些東西的規則，不需視窗也不需地圖：做到幾分、有沒有回應、看過沒有、道岔扳向哪邊、三節車停在哪裡或掛上的順序，以及存讀。列車怎麼停、怎麼掛上在 `JourneyGame`（`minds()`、`meetCar()`、`trainReach()`）。`HandWorksCheck` 測試。 |
| `src/Track/MachineShapes.h/.cpp`、`ShapeSmith.h` | 會動的機關與三節車的形狀：`parts()` 給出這一幀的部件，`boxes()` 給出擋人的盒子，數量與順序固定。頂點放在列車的同一個 buffer，所以陰影、倒影與光線追蹤不用另外處理。`ShapeSmith` 是蓋盒子、圓管與面的小工具。`HandReachCheck` 走到每一處。 |
| `src/Track/RelicShapes.h/.cpp` | 只有滑翔或潛水到得了的六樣東西（`Expedition::Relic`）與鐘樓的大鐘、鐘輪和繩子的形狀，放在列車的同一個 buffer。東西在哪裡、給什麼是 `ExpeditionPuzzles` 的 `relicPlace()` 與 `abilities()`。 |
| `src/App/JourneyWorks.cpp` | `JourneyPlay` 的一部分：手邊有什麼、按住 `E` 做多少、提示、聲音、蒸汽，拉大鐘的繩子，與第一次被擋下時鏡頭看向機關。 |
| `src/World/EraLayer.h/.cpp` | 遠征的三個時代，只有數字：每個區域的窗光、煙、機械速度與植被（`look()`），過去到荒廢在隧道最暗時換（`beginTunnelTransition()`、`takeFlip()`），列車到站後 7 秒甦醒，五座舊橋斷或修好；`worldEra()` 說現在是哪一張地圖（[ADR 0046](adr/0046-two-ages-two-maps.md)）。`JourneyPlay::showWorld()` 每幀把 `look()` 交給 `VulkanScene::setEraLook()`。 |
| `src/Track/JourneyWake.h/.cpp` | 整張地圖醒了多少：1,024×1,024 的一張圖，列車的光一路塗上去，不會退掉。合成時由 `tonemap.frag` 讀，`M` 的地圖與「亮了多少」也用它。 |
| `src/Track/JourneySound.h/.cpp` | 點亮群島的聲音，由 `TourAudio::Player` 播放：熄滅時稀疏、點亮後完整的一段旋律，車輪、風聲與鐘聲，全部即時合成。遠征改播六層配樂，每個醒來的小鎮多一種樂器，各自淡入淡出。`JourneyPlay::sync()` 每幀給鏡頭到列車的距離與方向：火車的聲音隨距離變小變悶，約 300 單位外聽不到；配樂、環境與介面的聲音不受影響。 |
| `src/App/JourneyTestMode.h/.cpp`、`JourneyEvents.cpp` | 點亮群島的測試面板（`F9`、暫停選單、`--test-mode`）。`JourneyTestMode` 只知道六頁有哪些按鈕、滑鼠與鍵盤按了哪一個，不需視窗；每個按鈕有名字，`--test-steps` 用同一批。`JourneyEvents.cpp` 是 `JourneyPlay` 的一部分，用遊戲自己的函式做：換時代（昔日時荒廢的那趟先收成文字，換回來時放回）、修斷橋、播演出、傳送、車廂、天氣與時刻。第一次改變世界前存一次檔，之後這趟不再存。`JourneyTestModeCheck` 測試。 |
| `src/App/JourneyPlay.h/.cpp`、`JourneyBuild.cpp` | 點亮群島的前端：進出這個世界時保存與還原設定，按鍵、鏡頭（`SceneCameras::hold()`）、站著與上車的人，以及 `--journey` 的自動玩家。`P` 的 Auto Ride 每幀問 `JourneyGame::autoRide()` 選檔：不鋪軌、不倒車、不選岔路，前面沒有軌道就停下並關掉自己；鏡頭依軌道與遮擋切換車頭與車後，手動切鏡後停止自動切換。`--journey-ride` 跳過開場後走同一套流程，不寫存檔。一次只有一個 `Mode`：`Ride`、`Foot`、`Drone`、`Look`；後兩個結束時回到人所在的地方（`m_afoot`），`Esc` 先退出它們與地圖（`back()`），演出中按住則跳過（`escape()`）。每幀 `play()` 走規則或演出，`comeUpon()` 把票券與景色交給 HUD，`showWorld()` 把時刻寫進設定，把時代與天氣交給 `VulkanScene::setEraLook()`、斷橋交給 `Archipelago::setBridgeBreaks()`；舊旅程與離開時兩者都還原。存檔由另一條執行緒從遊戲的副本寫出。旅人由 `kTravelers` 收起來，天氣、樂器與終章看醒來的小鎮；`meetWorld()`、`meetTrain()` 把方塊、水、鐵軌與車廂交給 `PlayerController`。`JourneyBuild.cpp` 是鋪軌（車上左鍵沿視線接軌續行，無人機或步行施工時停車）：準星指到的錨點、軌道或落點，預覽先過 `JourneyGame::allowed()` 與無人機的訊號（`judge()`），鋪與拆，挖開與放回地形。 |
| `src/App/JourneyHud.h/.cpp` | 點亮群島寫在畫面上與標在世界裡的東西，不需視窗：說明、按鍵、橫幅、卡片、前四步的教學卡片（`JourneyTutorial`：做到了才換下一張，`JourneyPlay::teach()` 告訴它做了什麼，做到哪裡由 `JourneyGame::taught()` 存檔）、演出的黑邊與字幕、儀表、地圖、懷錶、片名，與大燈、蒸汽、滑翔傘、浮標、回聲、極光與天文台的光束。只讀 `JourneyPlay` 每幀給的 `View`；文字以 `wrapped()` 折行，320×240 單位的最小介面也放得下。 |
| `src/App/ExpeditionCutscene.h/.cpp` | 遠征只能看的部分，不需視窗：89 秒的開場（十二個鏡頭，`introTakes()` 寫著各自的位置與看向哪裡；昔日的車站、小鎮、海岸與高架橋，旁邊有另一列車 `companion()`；隧道裡地圖與軌道一起換成荒廢的；剪到荒廢的車站，停在斷橋前）、終章的光與巡遊。`seek()` 跳到某一刻而不出聲，給測試面板用。旅人收起來時重逢在同一幀結束，沒有鏡頭。用 `lead()` 沿 `RailWay` 開車、轉時代、排聲部、給鏡頭與光；按住就跳到同一個結尾。`ExpeditionPlayCheck` 測試。 |
| `src/Edit/PlayerController.h/.cpp` | 點亮群島裡走路的人（純計算，不需視窗）：在方塊之間走、跑、跳、自動上一格、抓邊爬上一格；滑翔傘的下沉、俯衝、減速、轉向與熱氣流（`Thermal`）；浮在水面游泳並用 callback 攪動水面；潛水時沒有重力，跟著視線往任何方向游、停在原來的深度；踩得上鐵軌（`World::rails`）與車廂（`setBoxes()`），被車推開；`stridePhase()` 給走路的姿勢。跳車時帶著列車的速度。世界只透過 `World` 的函式得知。`PlayerControllerCheck` 測試。 |
| `src/Edit/DroneBuilder.h/.cpp` | 工程無人機（純計算）：訊號範圍是人與每個連通錨點周圍的圓（半徑 160，升級到 280）的聯集，靠近邊緣時平順減速；範圍輪廓、預覽的綠黃紅、超出訊號的原因。`RailLedger` 記鋪了與退回多少軌道（全額退回）；`TrainCall` 把列車叫到最近的錨點或放到指定的軌道上。`DroneBuilderCheck` 測試。 |
| `src/World/Archipelago.h/.cpp` | 點亮群島的地圖給畫面與規則的一面：`choose()` 用四元樹選現在畫哪幾塊（五級），自己的執行緒做 mesh，`take()` 交出做好的；`carve()`／`restore()` 為玩家的軌道挖開與放回；海燈的位置與模型、岸浪的範圍；`lighting` 是七個區域的燈光增益與窗戶的自發光，每幀可改，不重建網格。 |
| `src/World/Realm.h`、`RealmShape.cpp` | 地圖本身（`WorldEra`：昔日或荒廢，地形相同）：`shape(x, z)` 由座標算出地面高度、土質與河，七個區域的形狀，45 個有名字的地方（`Realm::site()`，7 個是大燈）。 |
| `src/World/RealmRails.h/.cpp` | 舊時代的鐵路：四條線的控制點、哪裡是橋、木架或玻璃隧道、彼此在哪裡相接、12 個車站；`WEATHERED` 是遠征時剩下的部分：五個斷口（`crossings()`）與被淹沒的路段（`overgrown()`），`gapAt()` 給地形判斷哪座橋已經不在。`Station` 有幾條軌道與側線；玻璃隧道的尺寸是 `kTubeOver`、`kTubeInner`、`kTubeOuter`，`keepsSeaOut()` 說海面下哪一點是乾的（管子與 Sunken Beach 的大廳裡面）。 |
| `src/World/RealmLand.h/.cpp`、`RealmSites.cpp` | 把一小塊地圖變成方塊：地面、河、舊鐵路的橋與隧道、樹；`RealmSites.cpp` 是城鎮、大車站、燈塔、礦場與天文台等建築，`ruin()` 從昔日的建築算出荒廢的。 |
| `src/World/RealmFar.h/.cpp` | 遠處的地：2 到 16 格併成一格的四級，第一次算好後存成 `data/saves/realm.world`。 |
| `src/World/JourneyMap.h/.cpp` | 把上面的地圖交給規則：整條舊鐵路變成軌道網、大燈與地方，還有會把整條鐵路騎過一遍的自動玩家（`Rider`）。`begin()` 可選完整的或遠征的鐵路，`change()` 在列車行進中換過去。 |
| `src/Track/TourGallery.cpp`（海底觀景廊） | OpenGL 與 Vulkan 共用拓寬的洞廳。展示列車接近洞穴時一併載入整段觀景廊和晶簇，離開後才移除。洞口框架、柱腳與晶座使用建置海床時快取的地形高度。碎礦以撞擊後實際秒數計算水阻、翻滾與沉降，抵達洞底回收。兩群熱帶魚沿閉合路線游動，魚頭朝路徑切線，水母隨縮傘上浮，巨型魷魚從廊頂通過。生物貼圖後依序放置 TNT 六面展開圖、礦車車身、玻璃與演出圖集。TNT 共用 WorldShape::kLandBlock 邊長，車斗沿用 TrainModel 的面板與材質。 |
| `src/World/CaveLayout.h/.cpp` | 量出挖通後的洞底、洞口與岩壁（`surveyCave()`，由 `findReef()` 呼叫），觀景廊、晶座與碎礦依此落腳。 |
| `src/Track/TourDragon.cpp`、`TourAtlas.cpp`（飛行動畫與演出圖集） | 演出圖集存放鱗片、石紋、皮膚、頭部與上顎共用的斜金眼及鼻孔貼圖。256×128 圖集的前 64 欄保留原有展開圖，右側加入透明翼膜、薄片牙齒、頭、腹甲及後足。黑龍和落葉用實際行車秒數相對撞拱時間驅動，石拱碎片沿用演出座標。出林時沿飛行方向以固定步長積分，爬升與俯衝共用每秒 43.74 單位的速度，撞拱後銜接等速轉彎，朝向在轉彎兩端漸變，俯衝後維持平飛，雙翼每秒拍動約 1.47 次，上拍時屈肘收翼，下拍加快並展翼。肩部起伏由頸部反向補償，撞拱後頭、頸、尾依序回彈。髖關節固定在骨盆兩側，撞拱後屈膝、伸踝，三趾朝尾端收攏，胸口維持平飛，頭頸先抬、嘴巴張大，腰部和尾尖依序跟上。轉彎時外側肩關節抬升，翼腕帶動整片翼膜，翼指和凹形後緣由貼圖決定。上下顎夾角的一半決定顎根短段內壁的方向與高度，齒列之間保持鏤空。胸與腰分開轉動，三節頸部及五節尾巴共用腹甲貼圖，頸部截面與尾根前三節逐節等大。軀幹長 8.5，尾長 21.25。圖集排在材質包圖像之後，優先保留材質包提供的生物貼圖。所有演出物件沿用既有渲染流程，共用深度與倒影。 |
| `src/App/main.cpp` | 解析命令列，切到 exe 所在資料夾（Linux 由 `/proc/self/exe` 得到），建立 `TrainWindow`、開啟視窗（Renderer 是 Vulkan 時以 Vulkan 開，開不起來就改回 OpenGL 並在標題畫面說明；畫到一半 Vulkan 出錯則關窗、跳訊息、下次用 OpenGL）並執行 `run()`；自動模式結束後回傳結果。 |
| `src/App/AppControl.h/.cpp` | 命令列（`--doctor`、`--screenshot`、`--renderer` 與場景參數）的解析、軌道檔格式檢查、資料夾檢查、畫面判讀與 PNG 寫入（RGB，或測試用合成材質包的 RGBA）；不需要視窗，由 `AppControlCheck` 測試。 |
| `src/Render/Vulkan/VulkanProbe.h/.cpp` | Vulkan 搬遷的步驟 0：經 volk 開啟 Vulkan loader、建立 instance、列出每張顯卡（種類、Vulkan 版本、驅動、記憶體、能否畫圖）與 validation layer，`chooseGpu()` 選出 renderer 會用的卡（`VulkanRenderer` 也用）；`--renderer vulkan --doctor` 印出清單。選卡由 `VulkanProbeCheck` 測試。見 [ADR 0022](adr/0022-vulkan-alongside-opengl.md)。 |
| `src/Render/Vulkan/VulkanRenderer.h/.cpp` | 步驟 2：instance（有 validation layer 就開並計數錯誤）、surface、裝置與 queue、swapchain（UNORM、FIFO）、command buffer、fence 與 semaphore；`drawFrame()` 用 dynamic rendering 把視窗清成一個顏色並呈現，視窗大小改變時重建 swapchain，最小化時不畫。步驟 3：1–3 幀同時在跑（每幀一組 command buffer、fence、semaphore），timestamp query 量 GPU 時間，記錄 CPU 等 fence／acquire 的時間，可切 vsync；`Workload` 是示範用負載（CPU 在等完 fence 後忙幾毫秒、GPU 多清幾次）；有 validation layer 時連 synchronization validation 一起開。步驟 4：`Overlay` 讓別的物件在同一個 rendering 裡畫；`makeBuffer`、`memoryType`、`runNow`（一次性命令）給它建資源；`captureNext()` 把下一幀讀回。步驟 10h：深度緩衝優先選帶 stencil 的格式（`hasStencil()`），每幀和深度一起清成 0，給 Lighting 關的平面陰影。步驟 10j、10k：`timeFrame()` 讓部件用 `TimeScope`／`Mark` 照 `PerfMarks` 多寫 timestamp（也計錄命令的 CPU 時間），`stageTimes()` 給 F3；fence、acquire、present 算 Swap / wait。 |
| `src/Render/Vulkan/VulkanGui.h/.cpp` | Vulkan 搬遷的步驟 4：用 Vulkan 畫 `ui::Gui`，和 `Ui/GuiGl` 吃同一份頂點（`ui::triangles`）與矩陣（`Gui::projection` 經 `vulkanFromOpenGL`）：atlas 經 staging buffer 進顯卡的 image、nearest sampler、descriptor set、push constant、pipeline（`src/Render/shaders/gui.*` 的 SPIR-V），每個在跑的幀一個 vertex buffer。`GuiParityCheck` 與 OpenGL 版逐像素比對。 |
| `src/Render/Vulkan/VulkanTerrain.h/.cpp` | Vulkan 搬遷的步驟 5：用 Vulkan 畫方塊島（方塊與植物、基本燈光），和 OpenGL 吃同一份打包好的頂點（`LandWorld::takePacked`）與燈光（`BlockMesh::Lights`）：頂點經 staging buffer 進 `DEVICE_LOCAL`，共用的 index buffer 把 4 個頂點變兩個三角形，每個在跑的幀一個 uniform buffer，一張貼圖一個 descriptor set（含 mip 層），深度測試，`Frustum` 剔除、依貼圖排序。步驟 7 起有 Sun pipeline（`blocksSun.vert` + `sun.frag`，植物擺動）與畫進陰影圖的 pipeline（`shadowBlocks.*`，葉子的洞照 alpha 切掉），陰影用光源的 `Frustum` 剔除。步驟 8c 起 `start()` 可以帶自己的貼圖：第二個 `VulkanTerrain` 畫海床。步驟 8e 起水的面也上傳，`recordLandWater()` 讓 `VulkanSea` 用海的 shader 畫；步驟 9c 起玻璃也上傳，`recordSeeThrough()` 先寫深度再按 alpha 疊顏色（反射裡連水）。步驟 10b 起 `setMoving()` 每幀給會動的景物，寫進那一幀自己的 CPU 可寫 buffer。10c 起每段帶材質標記；10e 起 `seeThrough()` 在主畫面最後畫水與玻璃。10i 起 `setPictures()` 換材質包的圖。10l 起沒有鏤空的貼圖用不含 `discard` 的 pipeline，島與海床剔除背面（`setCullSolidBacks()`）。 |
| `src/Render/Vulkan/VulkanResources.h/.cpp` | `VulkanTerrain`、`VulkanRide` 與 `VulkanSun` 共用的工具：`FrameData`（每幀 uniform buffer 的內容：Vulkan 的 view-projection 與 `BlockMesh::Lights`，std140）、`deviceBuffer()`（staging buffer 搬進 `DEVICE_LOCAL` 再一個 barrier）、`makeImage()`、`uploadImages()`（多張貼圖與 mip 層一次上傳，留在 `SHADER_READ_ONLY_OPTIMAL`）、`makeModule()`、`imageBarrier()`（顏色或深度）、`makePipeline()`（`PipelineSetup` 只寫不同的地方：shader、頂點格式、有沒有顏色、depth bias；步驟 10d 起可同時畫第二張圖 `secondFormat`，混色與第一張相同；步驟 10h 的 `stencil` 照 3DUtils 的 `setupFloor`／`setupObjects`／`setupShadows`，深度格式有 stencil 時自動報上 stencil 格式；步驟 10l 的 `cullBacks` 剔除背面，正面方向錄命令時用 `vkCmdSetFrontFace` 設）。 |
| `src/Render/Vulkan/VulkanDrawSets.h/.cpp` | `VulkanTerrain`、`VulkanRide` 與 `VulkanSeaLife` 共用的 descriptor set：set 0 是每個 frame in flight、每個 pass 一份的 `FrameData` uniform buffer（一直 mapped，`write()` 寫入），set 1 是一張貼圖與 sampler（`addPicture()`、`pointAt()`），set 2 是太陽的（`VulkanSun::layout()`）。也管它們的 pool 與 pipeline layout（`makeLayout()`，push constant 由各類別給）。 |
| `src/Render/Vulkan/VulkanSun.h/.cpp` | 步驟 7：Lighting 開的太陽光與陰影。`Overlay::prepare` 每幀畫 2048 細圖，當 `SunLight` 要求或光追陰影實際切換時重畫 4096 粗圖（大小見 `RenderPlan`），前後各一個 barrier；descriptor set 2（每幀的 `SunData` 與兩張圖）給 `VulkanTerrain`、`VulkanRide` 的 Sun pipeline（`sun.frag`）。投影的物體實作 `Caster::recordShadow()`。`SunData` 也帶水面高度、陰天程度（雲影、大氣霧）與畫面高度（`gl_FragCoord` 換成 OpenGL 由下往上數的列，陰影 PCF 的旋轉才對齊）。步驟 8a 起每個 pass（主畫面、海的反射、海的場景）各有一份 `SunData`（`setPass()`：鏡頭、水面以下切掉、HDR 輸出，另帶夜晚與濕度），水面附近的濕帶與水下的光照照 `AdvancedLighting` 畫。10a 起也帶列車頭燈，10c 起也帶特殊材質的參數與天頂、地平線的顏色（映出天空）；10d 起 Screen 時只有海的場景那一趟交給 `VulkanSea` 追蹤（`materialsTraced()`）；10m 起遠處列車蓋在快取粗圖的副本上（`setStampFarTrain()`，規則是 `SunLight::TrainStamp`）；10n 起每幀先烤 512² 雲影圖（`setBakeCloudShadows()`，`cloudMap.frag`）。`SunParityCheck`、`SceneryParityCheck` 與 `AdvancedLighting` 比對。 |
| `src/Render/Vulkan/VulkanPlantRays.h/.cpp` | 光線追蹤用的花草（ADR 0037）：每個 chunk 一個 `Shape`，每幀把相機附近會搖的用 `shaders/plantSway.comp` 彎成 `blocksSun.vert` 畫出來的樣子（同一份 `plantSway.glsl`），再更新加速結構，影子就跟著搖。`VulkanTerrain` 擁有它。`RayShadowCheck` 檢查。 串流的群島用 `beginStream()`、`follow()`：只做鏡頭 260 單位內的。 |
| `src/Render/Vulkan/VulkanRays.h/.cpp` | 光線追蹤的場景（ADR 0037），只在 `VulkanRenderer::rayTracing()` 時：底層加速結構 `Shape` 由 `VulkanTerrain`、`VulkanRide` 用自己的 vertex buffer 建一次（`Caster::makeRays()`），會動的每幀以 `makeNow()` 重建，海中生物共用一個立方體，頂層每幀在 `VulkanSun::prepare()` 重建（`addRays()`、`build()`），shader 用的 `Object` 表（頂點、每個 quad 的貼圖、樹葉的洞 `holes()`）。shader 端在 `shaders/rayTracing.glsl`。`VulkanSun` 擁有它，放在 set 2 的 binding 4、5；`RT Shadows` 開時 `lightShader()` 給 `sun.frag` 的 `SUN_RAYS` 版本。`RT Reflections` 開時 `VulkanSea` 的海面、陸上的水、濕地與材質換成 `REFLECT_RAYS` 版本（`shaders/rayReflection.glsl`），命中點的貼圖來自 `pictureSet()` 的貼圖陣列。`RayShadowCheck`、`RayReflectionCheck` 檢查。 `Store` 是串流世界的底層結構：在上傳的同一批指令裡建、幾幀後縮小、沒有一幀在用才釋放；群島的每一小塊（`VulkanTerrain`）與岔線（`VulkanRide` 的 `Siding`，木、鐵、道碴各一個）都用它（ADR 0045「光線追蹤」）。 |
| `src/Render/Vulkan/VulkanRayLight.h/.cpp` | 光線追蹤的間接光（ADR 0037 第 3 期，`RT Indirect Light`），`VulkanSun` 擁有，`VulkanSea::prepare()` 在畫場景前呼叫 `VulkanSun::traceLight()`：相機看到的深度（`Caster::recordShadow()` 換成相機的矩陣）、半解析度的光線（`rayLight.frag`，和上一幀累積）、沿表面模糊（`rayLightBlur.frag`）、放大（`rayLightSpread.frag`），`sun.frag` 從 set 2 的 binding 6、7 讀。開 `RT Shadows` 時也畫那張深度。資源在世界載入時建立（`VulkanSun::readyLight()`），玩到一半才開就在那一幀。`RayLightCheck` 檢查。 |
| `src/Render/Vulkan/VulkanShadowTiles.h/.cpp` | 光線追蹤開著時，把一張陰影圖切成小格（細圖 256×256 格、粗圖 512×512 格），每格記最近與最遠的深度（`shadowTiles.frag`），`VulkanSun` 擁有兩個（細圖、粗圖），放在 set 2 的 binding 8、9。`shaders/rayMaps.glsl` 用它和陰影圖決定哪些像素不用對整座島射光線（[ADR 0041](adr/0041-shadow-maps-before-rays.md)）。 |
| `src/App/StillPicture.h`、`src/Render/Vulkan/VulkanAverage.h/.cpp` | `Path Tracing`（ADR 0037 第 4 期）。`StillPicture`：純算術，`VulkanScene::frame()` 每幀把相機與其他會影響畫面的東西告訴它，它回答這是靜止畫面的第幾張（0：還在動），並給相機不到一個像素的位移（`StillPictureCheck`）。`VulkanAverage`：`VulkanSea` 在 bloom 之前把這張 HDR 畫面加進平均，再放回原處。張數經 `VulkanSun::setSample()` 進 `Sun` uniform，讓陰影與間接光（`rayPath.frag`，最多彈 8 次）每張用別的亂數。 |
| `src/Render/Vulkan/FgSync.cpp`、`FgSync.json` | [ADR 0044](adr/0044-vulkan-frame-generation.md)。只供 Windows Streamline 的單實例、單裝置呈現路徑使用。依交換鏈與影像索引管理呈現 semaphore，讓 Reflex Sleep 和延遲標記與影像取得、呈現操作共用同一把鎖，補上 DLSS-G 複製與清除所需的同步。 |
| `src/Render/Vulkan/VulkanFrameGeneration.h/.cpp` | [ADR 0044](adr/0044-vulkan-frame-generation.md)。管理 Streamline、Reflex 與 DLSS-G，依裝置能力套用 2× 到 6× 的固定倍率。將場景資料轉成螢幕座標，分開傳入場景與介面，逐幀統計實際呈現數量。 |
| `src/Render/Vulkan/VulkanDlss.h/.cpp` | [ADR 0043](adr/0043-vulkan-dlss.md)。管理 NGX、取樣偏移、歷史與運動向量。VulkanSea 在色調映射前重建 HDR，VulkanRide、VulkanTerrain 與 VulkanSeaLife 補上列車、陸地物件、植被與海中生物的運動，VulkanDrawSets 給地形與鋼軌額外的貼圖取樣器。 |
| `src/Render/Vulkan/VulkanSea.h/.cpp` | Vulkan 搬遷的步驟 8a：World > Water（Lighting 開）的天空與海面，和 `PostEffects` 一樣畫：`prepare()` 先把場景（`Drawer::recordScene()`：`VulkanTerrain`、`VulkanRide` 用 `sun.frag` 的 HDR 分支）鏡射畫進半解析度的反射圖，再畫進 `R16G16B16A16_SFLOAT` 的場景圖（天空先畫），複製一份顏色與深度給折射讀，再把海面網格畫回場景圖；`record()` 把它色調映射進視窗。這些 pass 保留 OpenGL 的列方向（只改深度範圍），OpenGL 的 shader 才能原樣用；每次換用途一個 barrier。`SeaParityCheck` 與 OpenGL 的 `PostEffects` 比對。步驟 8d 起相機在水下時，`VulkanSeaUnderwater.cpp`（同一個類別）在海面之後畫水下的後製：光柱圖、半解析度的光柱、深度感知模糊、先吃掉紅色的霧，都是全螢幕 pass（共用 `seaQuad.vert`）；微粒與氣泡在場景那一趟畫成點。步驟 8e 起海之後再複製一次場景，用第二份 uniform（`uIsland` 1）畫陸上的水。步驟 9a 起場景之後的全螢幕 pass 在 `VulkanSeaPost.cpp`。步驟 10d 起場景與反射多畫一張 RGBA16F 的材質圖（`kMaterialFormat`），陸上的水之後追蹤特殊材質的螢幕空間反射。步驟 10n 起場景的天空在島與海床之後才畫（`setDrawers(…, ground)`，深度 1、`LESS_OR_EQUAL`）。 |
| `src/Render/Vulkan/VulkanSeaPost.cpp` | Vulkan 搬遷的步驟 9a，`VulkanSea` 的一部分：場景之後的全螢幕 pass，和 `PostEffects` 的 `copyScene(true)`、`finish()` 一樣：夜裡（水面上）把場景複本縮成四分之一、模糊兩次，給海讀（`uMurk`）；Bloom 開時亮部縮成一半、模糊三次；God Rays 開時往太陽走過深度的光束（ADR 0032 第 2 期起兩者分開）；最後一個 pass 加上去。步驟 9b 起場景一畫完就做 SSAO（從深度算、模糊、乘進場景）與濕地面（複製場景、按 alpha 疊上反射），Water 關時也畫這些圖（沒有海；ADR 0032 第 2 期起太陽開著就一律經過這些圖，天空與色調映射不再要 Water、Bloom 或 SSAO）。步驟 9c 在陸上的水之後畫雨絲（線，微粒的 shader）。預覽的 O／`Bloom`、A／`SSAO` 開關。 |
| `src/Render/Common/SeaGlsl.h/.cpp` | 海面與陸地水面共用一份 GLSL。Vulkan 只在海面管線將 kOpenSea 特化為 true，陸地水面保留 uIsland 判斷，讓驅動程式在建立管線時去掉不使用的分支。一般與光追版本都沿用相同的 uniform 配置，頂點著色器與 OpenGL 仍讀取 uIsland。海的 GLSL（天空、海面、色調映射等，`PostEffects` 用的原文），與 `port()`：把 OpenGL 的 GLSL 1.20 轉成 Vulkan 的 GLSL 4.50（uniform 照 std140 排成一個 block 並記下 offset、sampler 各一個 binding、varying 給 location、改名），`shaderFiles()` 是 `src/Render/shaders/` 裡二十個產生的檔案（8a 六個、8d 六個、9a 四個、9b 的 `ssao`、`aoApply`、`wet.frag`、10d 的 `materials.frag`）；10d 起天空與海面多一個輸出寫進場景的第二張圖。 |
| `src/Render/Common/SeaPlan.h/.cpp` | 海的算式，不碰 OpenGL：海面網格的大小、中心與 quads，高度圖與波動方程式用的細網格（`fineSurface()`），岸邊距離場（`coastField`），太陽顏色、霧的濃度、水色、曝光（日出日落時縮光圈，朝太陽看再加倍）與飽和度，水下的光柱圖位置與深度（`shaftMap()`）、倒影的大小（`reflectionSize()`：視窗的四分之一，[ADR 0031](adr/0031-quarter-reflection-one-material-ray.md)）、微粒與氣泡的種子、顏色與點的大小。`PostEffects`（OpenGL）與 `VulkanSea` 都從這裡拿。 |
| `src/Render/Common/SeaUniforms.h/.cpp` | 天空、海與後製的 shader 每個 uniform 填什麼數字，兩個 renderer 只有這一份（[ADR 0040](adr/0040-one-list-of-uniforms.md)）：`SeaGlsl` 的每支程式一個函式（`sky()`、`water()`、`ssao()`、`composite()`……），經 `Setter` 寫出去；`PostEffects` 以 `GlProgram`（`glUniform`）、`VulkanSea` 以 `Block`（uniform block 的位元組）各實作一個。`Frame` 是大多數 pass 都要的相機、天空、時間與水面高度。兩邊真正不同的（陰影圖畫了沒、有沒有用光線追蹤反射）由呼叫的一邊傳進來。sampler 不在這裡。加一個 uniform：在這裡填，漏了 `SeaUniformsCheck` 會說是哪一個。 |
| `src/Render/Vulkan/VulkanRide.h/.cpp` | 步驟 6：用 Vulkan 畫軌道與列車，和 OpenGL 吃同一份資料（`TrackMesh::triangles()`、`TrainModel::parts()`）與燈光。列車頂點只上傳一次，每個部件的 model 矩陣、顏色與是否鏤空用 96 bytes 的 push constant 錄進 command buffer，再畫自己那段（`vertexOffset`）；軌道網格改變時等裝置閒下來換新的 buffer，木與鐵各一次 draw。`RideParityCheck` 與 OpenGL 版比對。步驟 7 起有 Sun pipeline（`modelsSun.vert` + `sun.frag`，熔爐會發光）與畫進陰影圖的 pipeline（只有 vertex shader）。 步驟 10c 起 push constant 的 `options.w` 帶材質（軌道的鐵是 Steel、列車每個部件自己的）。 步驟 10g：控制點的形狀接在列車頂點後面，`setPoints()` 照部件的方式畫（不進陰影圖）。步驟 10h：push constant 多一個 vec4，`light.x` 是那節車的天光（112 bytes）；`horizon()` 與 `planarShadows()` 兩個 overlay 用 `flat.frag` 畫 Fly 的地平線與 Lighting 關的平面陰影（`ClassicFrame.h`）；ADR 0032 起 `classicSea()` 畫平面海、`classicRain()` 畫雨。步驟 10i：`start()`／`setPictures()` 收軌道的圖，列車的圖重讀 `TrainModel::pictures()`。 |
| `src/Render/Vulkan/VulkanSeaLife.h/.cpp` | Vulkan 搬遷的步驟 8c：海中生物（珊瑚礁與沙地的魚、海龜、魷魚、發光魷魚、海豚），畫進 `VulkanSea` 的反射與場景（倒影裡照常畫，水面把水下的切掉，結果與 OpenGL 只在生物露出水面時才畫相同；每幀第一個 pass 算一次位置，其他 pass 畫同一批方塊）。吃 `OceanWorld::seaLife()` 的方塊清單（OpenGL 也從它畫），用 instancing：立方體的 24 個角（`SeaCreatures::kCube`，含每角在 box UV 裡的位置）上傳一次，每個方塊是一個 instance（132 bytes：矩陣、兩個角與發光、box UV、顏色）；方塊依圖排好，每張圖一個 `vkCmdDrawIndexed`（`firstInstance` 指到那段）。沒有材質包時全部一個 draw、綁一張白圖。`setPictures()` 把材質包的生物圖（`OceanWorld::lifePictures()`）各上傳成一張圖、一個 descriptor set；和 OpenGL 一樣不剔除背面（鰭兩面都畫，`OceanWorld` 給它 0.1 遊戲像素的厚度免得兩面搶深度），所有方塊同一個 pipeline。每個在跑的幀有自己的 instance buffer，不夠大時重做。`seaLife.vert` + `sun.frag`。 |
| `src/World/SeaCreatures.h/.cpp` | 材質包裡有圖的海中生物：鱈魚、鮭魚、鼓起的河豚、兩種熱帶魚、海龜、魷魚、發光魷魚、海豚，照方塊遊戲以像素為單位的模型（部位、樞紐、轉動與擺動）與 box UV 配置建好，所以材質包 `entity/fish/`、`entity/turtle/`、`entity/squid/` 與海豚（`entity/dolphin/dolphin` 或舊版的 `entity/dolphin`）的圖原樣貼得上；熱帶魚把花紋圖疊在底圖上、各用該品種的兩種顏色染色（`tropical()`）。`kCube` 是方塊 24 個角的順序、法線與每角在展開圖裡的位置，OpenGL 與 Vulkan 共用。程式不含任何遊戲原版的圖；由 `SeaCreaturesCheck` 測試（立方體逆時針朝外、每面切在展開圖的正確位置且不變形、每個模型看得到的面都在圖內、部位跟著父部位轉、合成的材質包讀取與缺圖時維持純色）。見 [ADR 0026](adr/0026-sea-life-in-texture-pack-pictures.md)。 |
| `src/Render/Vulkan/VulkanWaves.h/.cpp` | Vulkan 搬遷的步驟 8b：World > Waves 的另外兩種海浪，給 `VulkanSea` 的海面讀。Height Map：高度圖序列做成 `R8_UNORM` 的 3D image，mip 用 `WaterWaves::heightLevels()` 在 CPU 做好（和 OpenGL 上傳同樣的每一層），三個方向都重複的 sampler。Wave Equation：兩張 `RGBA32F` storage image 輪流（ping-pong），`waveStep.comp` 每格一個 invocation 走一步、`waveDrop.comp` 丟石頭，何時走幾步與網格平移由 `WaterWaves::GridSchedule` 決定（OpenGL 的 `WaterSurface` 也用它）；image 一直在 `GENERAL`，pass 之間與幀之間用 memory barrier。`readGrid()` 讀回網格給 `SeaParityCheck` 逐格比對。 |
| `src/Render/shaders/` | Vulkan 的 GLSL（`gui.vert`、`gui.frag`；步驟 5 的 `blocks.vert`、`blocks.frag`；步驟 6 的 `models.vert`、`models.frag`，每個部件的矩陣與顏色是 push constant；步驟 7 的 `blocksSun.vert`、`modelsSun.vert`、`sun.frag`（太陽光，由 `SunGlsl::port()` 產生，不要手改，重寫的方法同下）、`shadowBlocks.vert`／`.frag`、`shadowModels.vert`（畫進陰影圖）；步驟 8a 的 `seaQuad.vert`、`sky.frag`、`sea.vert`、`sea.frag`、`tonemap.vert`、`tonemap.frag`，由 `SeaGlsl::port()` 產生，不要手改，`SeaParityCheck --write-shaders` 重寫；步驟 8b 的 compute shader `waveStep.comp`、`waveDrop.comp`；步驟 8c 的 `seaLife.vert`，每個方塊一個 instance；步驟 8d 的 `shaftMap.frag`、`shafts.frag`、`shaftBlur.frag`、`underwater.frag`、`particles.vert`、`particles.frag`；9a、9b、10d 的後製 shader，都由 `port()` 產生）與 `check.ps1 -Stage shaders` 產生的 `SpirV.h`（SPIR-V 陣列，記著每個原始碼的 SHA-256；原始碼改了沒重產，`-Stage quick` 失敗）。 |
| `src/Render/shaders/*.glsl` | 不單獨編譯、給上面的 shader `#include` 的共用部分：`sunData.glsl`（`sun.frag` 的 `Sun` uniform，反射的光線也讀）、`rayTracing.glsl`（場景的 `Object` 表、`rayBlocked()`）、`rayReflection.glsl`（反射光線的命中點與顏色，ADR 0037 第 2 期）、`rayLight.glsl`（間接光三個 pass 共用的相機與法線）、`plantSway.glsl`（`blocksSun.vert`、`terrainMotion.vert` 與 `plantSway.comp` 共用的搖動）、`crossFade.glsl`（分塊地圖換細緻度時兩層各畫哪些像素，`sun.frag` 與 `shadowBlocks.frag` 共用，[ADR 0045](adr/0045-archipelago-in-pieces.md)）；`skyHorizon.glsl`、`materialOptics.glsl` 由 `SunGlsl::shaderFiles()` 從 `SkyHorizon.h`、`MaterialOptics.h` 產生，不要手改。 |
| `src/Render/Vulkan/VulkanScene.h/.cpp` | Vulkan 搬遷的步驟 10f：Vulkan 畫的世界，從預覽抽出來給遊戲視窗共用。擁有島、會動的景物、木棧橋（三個 `VulkanTerrain`）、`VulkanRide`、`VulkanSun`、`VulkanSea`、海床與 `VulkanSeaLife`；`start()` 依序啟動（太陽先），`setTrack()` 換軌道，`build()` 每幀把島與海床從執行緒交上顯卡，`frame()` 收這幀的相機與設定（`Frame`：時刻、Sun／Basic、Water、Waves、Bloom、SSAO、雨、軌道與列車零件、材質），填好每一塊，交回 renderer 要畫的 overlay（照 TrainView 的順序，GUI 最後）。`dropStone()` 排一顆石頭到下一個有海的畫面。步驟 10h：島與會動的東西是平面陰影的地板（`setFloor`），`Frame::horizon`／`planarShadows` 時地平線排最前、平面陰影排在玻璃與水之後。步驟 10i：`Setup::pack` 與 `setTexturePack()`：島、木棧橋、會動的、海床、海中生物與軌道都用材質包的圖（`LandWorld::pictureOf()`、`OceanWorld::pictures()`、`OceanWorld::lifePictures()`）。 |
| `src/Render/Vulkan/VulkanGame.h/.cpp` | Vulkan 搬遷的步驟 10f：Renderer 選 Vulkan 時，遊戲視窗本身（`TrainWindow` 以 `GLFW_NO_API` 開，沒有 OpenGL context）用的 Vulkan：`VulkanRenderer`、`VulkanGui` 與玩的那座島的 `VulkanScene`。`load()` 在 `glfwInit()` 之前找 Vulkan loader，`start()` 接上視窗；`enterWorld(flat)` 第一次與換島時啟動世界（平坦島或大島，`keepWorld`：換軌道時木棧橋重新站在島上、Chase 相機問 `solidAt()`；放不上顯卡時傳回空的），`loadWorld()` 把整件事放到載入執行緒上做，遊戲走這條（ADR 0038），載完前 `world()` 是空的；`worldGeneration()` 每個新世界加一，`leaveWorld()` 在回標題時等顯卡做完再放掉；`draw()` 把 `TrainView` 這幀的 `VulkanScene::Frame` 與介面畫進視窗（沒有世界時只有清除色與介面）；`captureNext()`／`captured()` 給 `--screenshot`。沒有 Windows 程式碼，`VulkanGameCheck` 在 Xvfb + lavapipe 上跑。步驟 10i：`enterWorld(flat, pack)`，`TrainView` 每幀把目前的材質包交給世界。 |
| `src/App/TrainViewVulkan.cpp` | 步驟 10f：`TrainView::drawVulkan()`，Vulkan 時取代 `drawFrame()`：標題畫面放掉世界；遊戲中進入這座島，軌道改了（點、方向、曲線、細分）才 `setTrack()`，用 `SceneCameras::cameraMatrices()` 算這幀的相機（也留給編輯、丟石頭與 Fly 接手），照 `SceneSettings` 與 `fillLightingFrame()` 填 `VulkanScene::Frame`；沒有這座島時交給 `VulkanGame::loadWorld()` 在自己的執行緒上載入（ADR 0038），載完之前每幀都是載入畫面（`layOutLoading()`，和 OpenGL 共用版面），建好後清成天空色（Lighting 關時 TrainView 的深藍），再排介面、畫進視窗。Vulkan 出錯時 `TrainWindow::vulkanFailed()` 關窗，`main` 改回 OpenGL。 |
| `src/Render/Vulkan/VulkanPreview.h/.cpp` | Vulkan 的預覽視窗（`GLFW_NO_API`；步驟 2–10e 時是 Renderer 選 Vulkan 開的視窗，10f 起只給 `--renderer vulkan --doctor`）：每幀清成 `AdvancedLighting::skyColor()` 的天空色，48 秒過一天，標題顯示時刻、fps、幀數、GPU 與 CPU 等待時間、顯卡；1／2／3、C、G、V 鍵切幀數、CPU 與 GPU 負載、vsync；步驟 4 起同樣的設定也是 `VulkanGui` 畫的按鈕，左上角顯示數字，F1 隱藏；Esc 或 `Back to OpenGL` 回 OpenGL，關窗結束程式。步驟 5 起畫 `VulkanTerrain` 的島（相機繞島轉），6 起有軌道與列車（`VulkanRide`，T 跟車、R 隱藏），7 起預設 Lighting: Sun（`VulkanSun`，L、P），8a 起預設 Water 開（`VulkanSea`，W），8b 起 N 切海浪、B 丟石頭（`VulkanWaves`），8c–8e 有海床、水下、陸上的水與 K／`Rain`，9 有泛光、SSAO、雨絲與玻璃，10a 起軌道站在木棧橋上（另一個 `VulkanTerrain`，`LandWorld::supportsPacked()`）、列車開頭燈，10b 起有風車、動物、熱氣球與花瓣（`LandWorld::movingPacked()`）；10f 起世界交給 `VulkanScene`，這裡只剩視窗、按鍵、相機與數字。`VulkanPreviewCheck` 在 Xvfb + lavapipe + validation layer 上真的跑（按鍵另見 ADR 0022）。 |
| `src/App/SavedOptions.h/.cpp` | `data/options.txt`：跨次執行保留的設定，一行一個 `名稱:值`（如方塊遊戲的 options.txt），有 `renderer:opengl|vulkan`（沒有時 Vulkan，ADR 0022 步驟 10 的結論）、`maxFps:<n>|display`（幀率上限，不是選單上的值就用預設 60）與 Video Settings 的 `graphics:`、`lighting:` 等行（`GraphicsSettings::lines()`）；不認得的行原樣保留。`TrainWindow` 建立時讀，`main.cpp` 把 Video Settings 交給 `TrainWindow::useSavedGraphics()`（沒有時依顯卡選預設檔並寫入；自動檢查不用存的設定），Renderer、Max FPS 改了就寫（`TrainWindow::setRenderer()`、`setMaxFps()`），Video Settings 改了也寫（`TrainWindow::graphicsChanged()`）。 |
| `src/App/GraphicsSettings.h/.cpp` | Video Settings（ADR 0032）：預設檔 Classic／Low／Medium／High 與 Custom、每個預設檔的細項（`apply()`）、從細項認出預設檔（`match()`）、`data/options.txt` 的行、F3 那一行；`Shadows` 是 Off／Low／Medium／High／Ultra 五級（第 3 期）。每個細項是 `GraphicsSettings.cpp` 最上面那張表的一列（`GraphicsDetail`：選單的名稱與選項、各預設檔的值、檔案的行、命令列參數、F3 的字、Classic 用不用得到），上面這些、`GameMenu` 的按鈕與 `AppControl` 的參數（`GraphicsChanges`）都照表做；新增細項是加一個成員、一列、在 `GameMenu` 所屬的那一頁加一個按鈕，再加渲染器怎麼用它；不碰 OpenGL 或 Vulkan，兩個渲染器讀同一份 `SceneSettings::graphics`。 |
| `src/Render/Common/RenderPlan.h/.cpp` | Video Settings 每一級畫多少（ADR 0032 第 3 期），不碰 OpenGL 或 Vulkan：`shadows()` 給 `Shadows` 每一級兩張陰影圖的邊長（Low 1024 細圖沒有粗圖，到 Ultra 4096＋4096）。`TrainView::drawAdvanced()` 交給 `AdvancedLighting::setShadowSizes()`，`TrainViewVulkan` 經 `VulkanScene::Frame` 交給 `VulkanSun::setShadowSizes()`；兩邊只照大小重做圖（Vulkan 先等手上的幀做完、重寫 set）。`waterReflections()` 給水面倒影畫不畫、佔視窗幾分之一、追不追畫面反射，`underwater()` 給水下光柱的步數，經 `PostEffects::setWaterDetail()`、`VulkanSea::setWaterDetail()` 用上。`ssao()`、`particles()`／`particleCount()`、`clouds()` 給 SSAO 的點數、雨與水下粒子畫幾成、雲畫不畫與多細，經 `setEffectDetail()` 用上，雲影另由 `setCloudShadows()` 交給 `AdvancedLighting`、`VulkanSun`。`renderSize()` 給 Render Scale 下 3D 畫面的大小（OpenGL 交給 `renderAdvancedFrame()`、Vulkan 經 `VulkanSea::setRenderScale()`）。`RenderPlanCheck` 檢查。 |
| `src/App/TrainViewControl.cpp` | 自動模式下每幀結束時：`--doctor` 回報 OpenGL 與 shader 路徑，`--screenshot` 從 back buffer（Vulkan 時從 `VulkanGame::captured()`）讀回畫面、存檔並判斷是否真的畫出東西，`--benchmark` 連續畫幀（列車行駛、不等 vsync），最後寫出 `PerfStats::report()`，然後關閉視窗。 |
| `src/Perf/PerfStats.h/.cpp` | 每幀時間分配：依序的階段（Setup、Shadow maps、Ray tracing、Reflection、Scene、Post effects、Overlay、Interface、Swap）與跨階段累加的景物（Land、Ocean、Track、Supports、Train、Water & glass），CPU 用 steady clock，GPU 用 `PerfGpu` 傳回的 timestamp 依打點順序配對（`PerfMarks`、`gpuStageTimes()`，Vulkan 也用同一套規則，`gpuTimes()` 收它算好的毫秒）；最近 600 幀的歷史、摘要（fps、平均／最小／最大／95%、1% low、`presented()` 收到的補幀後張數、`heldBack()` 是否被螢幕或驅動卡住）與 `--benchmark` 報告。只有 F3 開著或 `--benchmark` 時啟用，關閉時 `PerfScope` 什麼都不做。不需 OpenGL，由 `PerfStatsCheck` 測試。見 [ADR 0015](adr/0015-performance-screen.md)。 |
| `src/Perf/PerfGpu.h/.cpp` | `PerfStats` 的 GPU 端：每個打點一個 `glQueryCounter(GL_TIMESTAMP)`，四組輪流使用，三幀後結果已好才讀，不讓 CPU 等 GPU；context 重建時 `forget()`。 |
| `src/Perf/PerfOverlay.h/.cpp` | F3 效能畫面：左上角 fps（補幀時加上實際顯示的）、幀成本與可達 fps、CPU／GPU、瓶頸（`limitedBy()`）、1% low、視窗與內部解析度、記憶體（`PerfStats::memory()`、`VulkanRenderer::cardMemory()`）、相機與開關；右上角各階段與景物的 CPU／GPU 毫秒與比例條；左下角幀成本與幀間隔長條圖（120／60／30 FPS 線）。 |
| `src/App/TrainWindow.H/.cpp` | GLFW 視窗（OpenGL 相容 context，Renderer 是 Vulkan 時改成沒有 context 的視窗與 `VulkanGame`（步驟 10f，不交換緩衝區）、IME 關閉、Windows 上滾輪訊息先經自己的視窗程序；Linux 上以 `XMODIFIERS=@im=none` 關輸入法、F11 用 `glfwSetWindowMonitor`，見 [ADR 0033](adr/0033-linux-build.md)）與主迴圈 `run()`；持有唯一的 `CTrack`、`SceneSettings`、`GameMenu`、上一步歷史與 `advanceTrain()`。GLFW callback 經 `GlfwInput` 轉成 `InputEvent`，先給 `GameMenu`，沒用到才給 `TrainView`。見 [ADR 0010](adr/0010-glfw-window-and-game-menu.md)。 |
| `src/App/WindowsKey.h/.cpp` | （`.cpp` 只在 Windows 建置）遊戲中（`TrainWindow::locksWindowsKey()`）的 Windows 鍵：`WindowsKeyGate` 決定每個按下／放開要不要吃掉（放開跟按下走同一邊，`WindowsKeyCheck` 測試），`WindowsKeyHook` 第一次遊戲中時在自己的執行緒掛 `WH_KEYBOARD_LL`，迴圈忙也不會逾時。見 [ADR 0019](adr/0019-windows-key-while-playing.md)。 |
| `src/App/GameMenu.h/.cpp` | 用 `Ui/Gui` 畫出的介面：左上角按鍵提示、九格快捷欄、狀態列，啟動時的標題畫面（`Title`，泥土背景，不載入世界：`inWorld()` 為假時 `TrainView::worldReady()` 放掉兩個島與海床；`SelectWorld` 選島或平地，由 `CallBacks` 的 `playIsland()`／`playFlat()` 切換；`Options` 進設定畫面），以及 Esc 打開的選單（`Pause`、`Ride`、`Camera`、`Track`、`Lighting`、`World`、`TexturePacks`、`Controls`、`Load Track`、`Save Track`），和取代系統訊息視窗的 `notify()`（訊息與 OK）、`confirm()`（Yes／No）；全部只讀寫 `SceneSettings` 與呼叫 `CallBacks`。 |
| `src/App/SceneSettings.h` | 控制項目前的值：Run、速度、ArcLength、相機（`CameraView`）、曲線種類、Edit、光影開關、時間、時間停止、水、雨、景物。介面（`GameMenu`）、`TrainView` 與 callback 都只讀寫這裡。 |
| `src/App/CallBacks.H/.cpp` | 選單按鈕與快捷欄的動作：新增刪除控制點、步進、軌道載入儲存、Reset、Grand Tour、材質包。 |
| `src/Ui/Gui.h/.cpp` | 方塊遊戲風的即時模式介面：每幀呼叫 `button()`、`toggle()`、`cycle()`、`slider()`、`list()` 同時畫出元件並回報是否被使用；滑鼠以 `feed()` 在幀之間送入（按下即觸發），`feed()` 回報介面是否吃掉事件；GUI 縮放照方塊遊戲的 Auto（至少留 320 x 240 單位）。`shapes()` 收別人排好的三角形（步驟 10g 的編輯輔助線），`ui::triangles(gui)` 先輸出它們再輸出元件。`backdrop()`（步驟 10h）把整個視窗鋪成暗的泥土（atlas 裡的 DIRT 格），標題與載入畫面用，兩個 renderer 相同。滾輪換成整列捲動（`wheelRows()`）。不需 OpenGL，由 `GuiCheck` 測試。見 [ADR 0009](adr/0009-own-block-game-style-ui.md)。 |
| `src/Ui/PixelFont.h/.cpp`、`UiAtlas.h/.cpp` | 自己畫的 ASCII 像素字型（最寬 5、高 7 加一行下伸）與元件貼圖（按鈕三態、滑桿槽、面板、快捷欄格子、快捷欄圖示），合成一張 256 x 256 atlas，以九宮格伸縮。 |
| `src/Ui/GuiGl.h/.cpp` | 上傳 atlas（nearest 取樣），每幀把 `ui::triangles()` 的頂點放進 vertex buffer，用小 shader（矩陣是 `Gui::projection()`）一次畫完；GL context 重建時 `forget()`。載入畫面、選單與快捷欄都由它畫。Vulkan 版是 `VulkanGui`。 |
| `src/App/TrainView.H/.cpp` | OpenGL 畫面：場景繪製（`setProjection()` 把 `SceneCameras` 算的矩陣交給 OpenGL）、滑鼠鎖定、把輸入分給控制點編輯（`PointEditor`）與相機（`SceneCameras`），實作它們要的 `SceneView`、觸控板與滾輪訊息；狀態文字交給 `GameMenu` 畫在快捷欄上方。 |
| `src/App/TrainViewEffects.cpp` | 把 `SceneSettings` 的光影設定轉成 `LightingFrame`，並呼叫 `renderAdvancedFrame()`。 |
| `src/Render/Common/SunGlsl.h/.cpp` | Lighting 開的光照 fragment shader，兩個 renderer 只有這一份（[ADR 0039](adr/0039-one-sun-shader.md)）：`openGlFragment()` 是 `AdvancedLighting` 編譯的 GLSL 1.20，`port()` 把 uniform 換成 `sunData.glsl` 的 `Sun` 欄位、開關換成比較、varying 換成輸入，產生 `sun.frag`。只有 Vulkan 有的（光追陰影與間接光、鏤空的切法、陰影取樣的轉法）寫在 `#ifdef VULKAN` 或 `kVulkanRays`。加一個 uniform：這裡用 OpenGL 的名字，`kNames` 寫它在 Vulkan 叫什麼（漏了 `SeaParityCheck` 會說是哪一個）。 |
| `src/Render/Common/SunLight.h/.cpp` | Lighting 開的算式，不碰 OpenGL：`LightingFrame`（每幀的輸入）、`SunLight::plan()` 算出 `Plan`（太陽或月亮的方向與顏色、天空與地面環境光、霧色與濃度（`haze()`：雨天較濃，天完全黑了之後也稍濃）、天完全黑了沒（`sky.night`，給只在夜裡的效果；黃昏、暮光到 `kTwilightEnd` 約 19:15 才結束）、方形太陽還露在海平線上沒（`sky.sunUp`：陽光隨方塊沉下漸暗、一起消失，天空、水面反光與光束都跟著它）、兩張陰影圖的光源 view／projection／查表矩陣與 bias、粗圖要不要重畫與要不要畫列車（`trainApart`：列車另外蓋印時，列車移動不讓粗圖重畫）、頭燈）、`FarShadowState`（粗圖的快取狀態）、`TrainStamp` 與 `sphereRect()`（ADR 0030 的蓋印何時要做、複製哪一塊、列車畫在哪；Vulkan 步驟 10m 起兩邊共用）、`skyColor()`。`AdvancedLighting`（OpenGL）與 `VulkanSun` 都從這裡拿。 |
| `src/Render/OpenGL/AdvancedLighting.h/.cpp` | 跟著鏡頭的兩層 shadow map（鏡頭附近 150 單位每幀重畫的細圖、外圍 600 單位對齊粗格點並快取的粗圖：只在中心超出遲滯半徑、太陽方向或靜態景物改變時重畫；列車只有影子超出細圖時才畫進粗圖；`setStampFarTrain()` 開著時粗圖不含列車、存在另一張圖，列車移動時只把它所在的矩形複製回來再蓋印上去，見 [ADR 0030](adr/0030-far-train-stamp-and-cloud-map.md)；交界處混合）、IGN 旋轉軟陰影與雲影（`setBakeCloudShadows()` 開著時每幀先把焦點周圍 2048 單位的雲影算成一張 512² 的圖，shader 讀圖）、GLSL 逐像素 Fresnel 光照／冷暖環境反彈光、大氣霧、日夜與頭燈。見 [ADR 0023](adr/0023-render-caches-across-passes.md)。光照 shader 編成兩支 program：`kCutout` 丟掉鏤空貼圖透明的 texel，`kOpaque` 完全沒有 `discard`，讓顯示卡在跑 shader 前就先做深度測試；`begin()` 兩支設同樣的 uniform。倒影的水面以下用 `GL_CLIP_PLANE0` 與 `gl_ClipVertex` 由硬體切掉，不在 shader 裡丟。見 [ADR 0028](adr/0028-lighting-without-discard.md)。 |
| `src/Render/OpenGL/GlProgram.h/.cpp` | 一支連結好的 OpenGL program 與它的 uniform（名稱、位置、型別，只查一次），依名稱設定；`texture()` 綁貼圖並把 sampler 指過去。是 `SeaUniforms::Setter` 的 OpenGL 版，`PostEffects` 與 `WaterSurface::bind()` 用。 |
| `src/Render/OpenGL/PostEffects.h/.cpp` | 浮點 frame buffer 與後製（主場景的天空在島與海底之後才畫，只畫深度還空著的地方，見 [ADR 0030](adr/0030-far-train-stamp-and-cloud-map.md)；海的 GLSL 在 `SeaGlsl`、不碰 OpenGL 的算式在 `SeaPlan`，uniform 填什麼在 `SeaUniforms`，`VulkanSea` 也用）：天空（多層積雲與高空卷雲、雙層著色星空、微弱銀河與晴夜極光）、水面（島上暗青綠的池塘與深藍海面、海岸線 SDF 碎浪、泡沫網（島上的水沒有白沫）、平面反射邊界天空融合、銀藍月光帶與高俯視角高光）與 IGN 抗鋸齒 SSR（`World` > `Reflect` 為 `Sky` 時，水面只查天空環境貼圖 `skyEnv()`（`SeaGlsl`），不畫反射 pass、不做 SSR、不建夜晚的 `m_murk`；Vulkan 同樣（`setSkyMapped`））、夜晚海面把倒影中暖黃的燈光沿畫面往上取樣、拉成隨浪晃動的細長倒影，近岸水域稍亮、雨與濕地天空雲層反射、深度邊界保留 SSAO、軟門檻多半徑 Bloom、god rays（太陽周圍沒有東西遮住時減弱：海上朝低處的太陽看不會整片蒙白；這時天空以外的像素（海面）幾乎不加光束，閃光之間的海保持深藍）、ACES 與調色（螢光綠拉向橄欖色、淺海青色稍灰）與防色帶 dithering，以及合成之後只在 OpenGL 畫的非寫實畫風（`Video Settings` > `Style`，`kStyleFragment`：在合成好的畫面上做深度與亮度邊緣描邊、色階、鉛筆排線、Kuwahara 油畫；Vulkan 的預覽與遊戲視窗都沒有）。 |
| `src/Render/OpenGL/PostEffects.cpp` 的水下光柱與 `m_murk` | 水下光柱每幀先把 `waterShaftField()` 在八個深度畫成兩張圖（攝影機附近 400x400），光柱每一步只讀圖。畫水面前 `copyScene()` 複製場景給折射用，夜晚從水面上看海時，另以 `kMurkFragment` 依深度只留下水面以下的畫面，存成四分之一大小、模糊兩次的副本（`m_murk`），海面用它加上水下被照亮處在水裡散開的微光；白天、水下與池塘不建這張副本。 |
| `src/Render/Common/Materials.h/.cpp` | 特殊材質：`Id`（Steel、Iron、Gold、Gem、Glass、Ice、Snow、Prismarine、Lava）、每種的參數（`Params`：roughness、metallic、reflectance、clear coat、sparkle、iridescence、emissive）與預設值、`tag()`（材質編號加上遮罩：整張貼圖、只有彩色的點、只有亮的部分、只有灰的部分）、`Table` 的 uniform 陣列與 `data/materials.txt` 讀寫。不需 OpenGL，由 `MaterialsCheck` 測試。見 [ADR 0024](adr/0024-special-materials.md)。 |
| `src/Render/Common/MaterialOptics.h` | 光照 shader 與 `PostEffects` 共用的 GLSL：材質映出的天空（`materialSky()`）與地面、第二個 color target 的打包與解包。（`SunGlsl` 也放進 Vulkan 的 `sun.frag`） |
| `src/Render/Common/MaterialLighting.h` | 特殊材質怎麼受光的 GLSL：哪些 texel 是材質（`materialMask()`）、GGX 高光（`ggxSpecular()`）、薄膜色（`thinFilm()`）、閃光（`glint()`，雜湊不用 `sin()`，Hoskins 折疊版）。OpenGL 的光照 shader 與 Vulkan 的 `sun.frag` 共用（`SunGlsl` 放進兩邊）。 |
| `src/Render/OpenGL/WaterSurface.h/.cpp` | 海面 `Height Map`、`Wave Equation` 與 `Blend` 模式的 GPU 部分：高度圖序列的 3D 貼圖、波動方程的兩張 RG32F 貼圖與 FBO（每步一個全畫面 pass，擾動一次最多 8 個）、交給海面 shader 的 uniform 與 GLSL（`waveHeightVertex`、`waveNormal`、`Blend` 的 `blendSlope`）。每幀做什麼由 `WaterWaves::GridSchedule` 決定，`VulkanWaves` 也用它；`readGrid()` 給檢查讀回網格。見 [ADR 0021](adr/0021-height-map-and-wave-equation-water.md)、[ADR 0027](adr/0027-blended-waves.md)。 |
| `src/Render/Common/WaterWaves.h/.cpp` | 海面波浪模式的純計算部分：模式名稱與各模式讀什麼（`usesHeightMaps`、`usesGrid`、`fineMesh`）、高度圖載入（課程序列資料夾或 atlas）、兩個 API 共用的 mip 層 `heightLevels()` 與三層疊加 `heightAt()`、波動方程 `WaveGrid`（與 shader 同一套公式的 CPU 版）、跟隨鏡頭的整格移動、顯示卡上網格每幀的排程 `GridSchedule`（`Blend` 沒有擾動時睡著）與海面 shader 的數字 `surfaceUniforms()`（OpenGL 與 Vulkan 共用）、列車入水與尾流 `TrainSplash`、雨滴、兩者合起來每幀攪動網格的 `Stir`、視線與海面交點；由 `WaterWavesCheck` 測試。 |
| `src/Render/Common/SkyHorizon.h` | 天空、雲層、雲影、極光與大氣霧共用 GLSL：地平線色帶（日出、日落時天空深紅、往上暗酒紅，橘紅只在太陽附近，加上黃昏時更亮更集中、外圈偏橘紅的太陽光暈與 `skyGradient()`）、多層積雲（含朝太陽多步透光與 Mie 銀邊）與高空卷雲、晴夜極光 `skyAurora()`（背對月亮的一兩道彎折光幕，每條視線解一次與光幕的交點，光束只隨沿光幕的位置變化）、夜空何時出現（`skyMoonUp()`：月亮隨暮光變暗浮現，到 `SunLight::kTwilightEnd` 約 19:15；`skyStarsOut()`：星星與極光等暮光退去才出現；`skyAuroraActivity()`：極光依動畫時鐘偶爾出現一到六分鐘，約四分之一的時間）、投影到陸地與海面的柔和雲影 `skyCloudShadow()`、給池塘／水面邊界／雨天水窪反射共用的 `skyDomeColor()`，以及含低空微霧與前向太陽散射（`hazeSun()`）與月光（`moonGlow()`）的 `aerialFog()`，兩者天空也加上，天空的漸層用 `skyUp()` 在地平線放平，天空與霧才接得起來沒有線；雲層有固定的高度，從相機位置算視線碰到雲的地方（`skyLayerAt()`），相機移動時雲留在原地；水面倒影從相機在水下的倒影位置看（`skyMirrored()`）。雲影仍用自己的高度 420。從高空看（`skyHigh()`），霧最多只蓋到留下 `kHazeKeeps` 的海，海面（`SeaPlan::kHorizon`，相機的 `kFarPlane` 更遠）一路到地平線才和天空相接；靠近水面時遠處的海仍融進天空。 |
| `src/Render/Common/UnderwaterOptics.h` | 海面 Gerstner 波、水下折射、焦散、光束場與水色常數，由海面、光照、光束與水下霧四個 shader 共用。20 道短波的方向、頻率、速度、相位與斜率事先算好，寫成常數表 `kDetailWave`／`kDetailPhase`（`SeaParityCheck` 照原本的規則重算核對），每個像素只查表。焦散用池塘的光紋 `pondCaustic()`（細網加上較寬、較慢的光帶），池塘的水面也用它；海床上沿折射的陽光往上找到水面的位置去取樣，圖樣放大兩倍，配合海的方塊大小（[ADR 0034](adr/0034-sea-bed-caustics-from-the-pond-net.md)）。 |
| `src/Render/Common/Headlight.h` | 列車頭燈照到哪裡的 GLSL（`headlightReach()`：圓錐、邊緣柔和、隨距離變暗、110 格外沒有；`headlightTint()`：水下偏冷白），OpenGL 的光照 shader 與 Vulkan 的 `sun.frag` 共用（`SunGlsl` 放進兩邊）。燈在哪、朝哪由 `headlightPose()` 算（`SunLight::plan()` 與 Classic 的 `ClassicFrame::headlight()` 共用），列車在哪、朝哪由 `TrainModel::pose()` 算。 |
| `src/World/LandWaterMotion.h` | 島上的水怎麼動（水面輕微起伏、落水處攪動、瀑布朝空氣的面輕微擺動），光照 shader 與水面 shader 共用，依 `LandWorld` 寫在頂點上的標記。 |
| `src/Render/Common/MatrixMath.h` | column-major 4×4 矩陣：乘法、反矩陣，以及相機用的 `perspective`、`lookAt`、`ortho`、`translation`、`rotationX`，列車部件用的 `rotation`／`translate`／`rotate`（等於 `glRotatef`／`glTranslatef` 乘在右邊），會動的景物用的 `transformPoint`／`transformNormal`，與 `vulkanFromOpenGL`（Vulkan 的 y 向下、深度 0..1）；`CameraMatrices` 是一個視角的 projection 與 view。不用 OpenGL，由 `CameraMatrixCheck` 測試。光影的陰影相機也用這裡的 `lookAt`／`ortho`。 |
| `src/Track/Track.H/.cpp` | 控制點容器、三種樣條的位置與切線、`trainU`、軌道文字檔讀寫。 |
| `src/Track/ControlPoint.H/.cpp` | 控制點位置、方向向量；`draw()` 用 OpenGL 畫 `ControlPointShape` 的形狀。 |
| `src/Render/Common/ClassicFrame.h` | 步驟 10h：Lighting 關這一幀在方塊與遊樂設施之外多畫的東西，兩個 renderer 共用的數字與規則：Fly 的地平線（範圍、顏色、四角）與平面陰影（壓平矩陣、半透明黑、何時畫：Lighting 關、Shadows 開、不是 Top、平坦島）；ADR 0032 第 2 期起還有 Water 開時的平面海（`kSeaColour`、`seaWanted()`：在水位、到地平線、半透明，底下畫海床）；第 3e 期起還有頭燈（`headlight()`：固定光源多一盞聚光燈）與雨（`rainLines()`：處理器算好的雨絲）。`TrainView`、`setupShadows()` 與 `VulkanRide` 讀它，由 `ClassicParityCheck` 測試。 |
| `src/Edit/ControlPointShape.h/.cpp` | 步驟 10g：控制點的形狀當資料（沒有頂面的方塊加指向 `orient` 的金字塔，九個 quad 與法線）、`model()` 矩陣、`parts()` 給 `VulkanRide`；`pick()` 從滑鼠那個像素沿視線打進每個點的三角形，取最近的（沒打到再試周圍 5×5 像素），取代 OpenGL 的 `GL_SELECT`。由 `EditingAidsCheck` 測試。 |
| `src/Edit/SceneCameras.h/.cpp` | 五個相機（`CameraView`）：World 的 `ArcBallCam`、Fly 的 `FlyCam`、Train 的轉頭、Chase 的跟隨與繞著列車轉、Top 的正交投影。`cameraMatrices()` 依選的相機算出這一幀的投影與視角（純數字，兩個 renderer 共用；Chase 每次呼叫前進一步，所以一幀只呼叫一次），`frameDrawn()` 記下畫出來的相機，給點選、丟石頭與切到 Fly 時接手（`lastCamera()`）。不碰視窗與 OpenGL，由 `SceneCamerasCheck` 測試。 |
| `src/Edit/PointEditor.h/.cpp`、`SceneView.h` | 控制點編輯：選取、把手拖曳、`G`／`R`、新增點的放置模式、Fly 建造與拿著點走，以及把手、黃點、白框的排版與快捷欄上方的狀態文字。事件的順序：進行中的編輯最先（`editInProgress()`），相機沒用到的滑鼠鍵與按鍵再給 `pushEvent()`、`hover()`、`editKey()`。相機問 `SceneCameras`，其他需要畫面的東西都經 `SceneView`（設定、按鍵、軌道、滑鼠鎖定、上一步；相機也用它）問，不碰視窗與 OpenGL，所以 `PointEditorCheck` 能直接餵事件測。 |
| `src/Edit/EditOverlay.h/.cpp` | 步驟 10g：編輯輔助線的畫家（`Painter`）：世界座標的線、點、多邊形經相機換成視窗像素的三角形（相機後面的部分先切掉；線是帶淡邊的帶子、點是圓或方塊），放進 `Gui::shapes()` 由兩個 renderer 照介面的方式畫。移動把手、Track > Samples、新增點的黃點、Fly 的白框與準心都經過它（`TrainView::layOutEditOverlay()`）。`inWorld()` 之後畫的光帶著深度，Vulkan 會用場景的深度擋住它們（ADR 0045）。 |
| `src/Track/TrackRenderer.H/.cpp` | 鐵軌與枕木繪製、累積弧長表、`makeTrackFrame()`。`TrackMesh` 把枕木、鐵墊板與道釘、鐵軌（軌頭、軌腰、軌底的斷面沿曲線掃出）算成世界座標的頂點，只在控制點位置或樣條改變時重算；`TrackRenderer` 放進一個 vertex buffer，每個 pass（shadow map、倒影、主場景）都畫同一份。見 [ADR 0016](adr/0016-track-vertex-buffer.md)。鐵軌的取樣點來自 `TrackSampling`，開關改變時也重算；`drawSamples()` 畫出取樣點（`Track` > `Samples`）。`TrackMesh::triangles()` 把同一份頂點的 quads 與 quad strips 變成三角形 index（木頭在前），`trackWoodPixels()`／`trackIronPixels()` 是內建貼圖，兩者不需要 OpenGL，給 `VulkanRide`。`trackPictures()`：優先由 `Pack::railPictures()` 將直軌貼圖拆成枕木與鋼軌，失敗時依序用木板與鐵塊、內建貼圖，OpenGL 與 Vulkan 共用。 |
| `src/Track/TrackSampling.h/.cpp` | 鐵軌取樣點（純計算）：固定每段等分，或自適應細分（段內離弦超過 0.02 單位或轉角超過 2 度就對半切，控制點必為取樣點、Linear 轉角兩側補點）；由 `TrackSubdivisionCheck` 測試。`pathEveryUnit()` 是整條軌道每隔約一單位的點，木棧橋沿它規劃。見 [ADR 0020](adr/0020-adaptive-track-subdivision.md)。 |
| `src/Track/TrainModel.h/.cpp` | 列車模型：車體與乘客各部位靜態幾何放進單一 vertex buffer，各節車廂位置與曲率以 `PlacementCache` 跨 pass 快取（只在 `trainU`、樣條或控制點改變時重算，`vehiclePositions()` 也讀它，見 [ADR 0023](adr/0023-render-caches-across-passes.md)）；另提供 `Chase` 相機用的列車長度、乘客高度與沿軌道往回取點，以及頭燈用的列車位置、前進方向與上方（`pose()`，不需 OpenGL）。`parts()` 把一列車算成部件清單（頂點範圍、貼圖、顏色、外層鏤空、發光、每節車上燈籠般的微弱暖光（只在暗處看得到）、自己的 model 矩陣，用 `MatrixMath` 算，不用 GL 矩陣堆疊），`draw()` 逐筆 `glMultMatrixf` 畫出，`VulkanRide` 用同一份清單（Vulkan 搬遷步驟 6）。各節車廂看得到多少天空由 `TrainView::updateTrainSky()` 每幀以五條往上與斜上的射線（`chaseBlocked()`）估計並平滑，經 `setSkyLight()` 寫進該節的天光（光照 shader 的 `vExtra.w`），隧道裡的礦車不再映出整片天空；礦車與連結桿標成 `Materials::Iron`。 遠征用蒸汽機車與客車（[ADR 0047](adr/0047-grand-train-solid-rails.md)），`carBoxes()` 給擋人的盒子，`personPose()` 是站、走、跑、跳、滑翔與游泳的姿勢。 |
| `src/Track/TrainModel.*` 的圓滑列車 | `vertices()` 除了方塊外形，還有 `SubdivisionSurface` 細分 1–3 次的圓滑外形，`setSubdivision()` 只改 `parts()` 指到哪一級；`paintCage()` 畫控制網格與細分後的網格線（`Ride` > `Smooth Train`、`Level`、`Cage`，見 [ADR 0036](adr/0036-catmull-clark-smooth-train.md)）。 |
| `src/Track/SubdivisionSurface.h/.cpp` | Catmull-Clark 細分曲面（純計算）：四邊形控制網格的 `subdivide()`（含有銳利度的摺痕與開放邊界、逐面的貼圖座標）、平滑法線、`fit()` 拉回原本的盒子、`cellCage()` 由格子產生控制網格；由 `SubdivisionSurfaceCheck` 測試。見 [ADR 0036](adr/0036-catmull-clark-smooth-train.md)。 |
| `src/Edit/ChaseRig.h/.cpp` | `Chase` 相機的取景數學（純計算）：依列車長度、乘客高度與視野算出在車後多遠、多高，空間不夠時降低並拉近（`fit()`），以及拖曳時繞列車中段轉動（`orbit()`）。`Follower` 負責每幀跟隨：看相機接下來要經過的軌道（到車頭前方至少 30 單位，車越快看得越遠：`aheadFor()`）每一點上方的空間，越遠的低頂影響越小，所以提早慢慢降低，抵達時已經在頂下；車越快，每單位距離允許的降低越少，不論車速，下降都不超過每秒 6 單位（`kDescentRate`），高速時也不會到隧道口才被壓下；以臨界阻尼彈簧移動，速度不會突變；最近只到乘客身高 1.5 倍。由 `ChaseRigCheck` 測試（含模擬穿過隧道與低懸崖）。`SceneCameras` 量列車速度（車頭每秒移動距離，平滑約 0.25 秒），每幀沿軌道每 0.25 單位（高速時較疏：`spacingFor()`）取樣（`sampleTrack()`）、以 `LandWorld::solidAt()`／`OceanWorld::solidAt()` 回答哪裡有方塊（`TrainView::chaseBlocked()`）；`SceneCameras` 用另一個 `HeadLook`（`chaseLook`）記錄轉動角度，轉到方塊後時把鏡頭拉近到方塊前。 |
| `src/Edit/TransformGizmo.h/.cpp` | 控制點移動把手的挑選、拖曳換算與繪製（都是純數學：`draw()` 交給 `EditOverlay::Painter`）。 |
| `src/Edit/TrackInsert.h/.cpp` | 找出點擊處的軌道參數，在該處插入控制點（軌道仍經過點擊處）、刪除控制點並重新對應 `trainU`；純數學，由 `TrackInsertCheck` 測試。 |
| `src/Edit/TrackHistory.h/.cpp` | 控制點的上一步／下一步：每次修改前存一份整條軌道（點、`trainU`、選取）的快照；由 `TrackHistoryCheck` 測試。 |
| `src/Edit/EditKeys.h/.cpp` | 把按鍵轉成編輯指令（鍵位來自 `KeyBinds`）；Fly 相機下新增、刪除用 Fly 自己的鍵，預設避開飛行鍵。 |
| `src/Edit/KeyBinds.h/.cpp` | 每個鍵盤指令的名稱、分組與兩個按鍵（含 Ctrl／Shift／Alt），比對按鍵、判斷同一相機下的衝突、讀寫 `data/keybinds.txt`，並把飛行鍵交給 `FlyCam::setKeys()`。`TrainWindow` 持有一份，`GameMenu` 的 `Controls` 畫面修改它。見 [ADR 0014](adr/0014-key-binds.md)。 |
| `src/World/LandWorld.h/.cpp` | 方塊島嶼：地形與生態、建築、水、沿 `Grand Tour` 挖出淨空、光照烘焙、會動的景物、木棧橋；在背景執行緒建造。木棧橋（柱、托梁、橫樑與斜撐、燈籠、藤蔓與積雪，木頭依生態區；柱子直接插進地面或海床；斜撐固定為橫樑間左右交替的單根斜撐；間距、燈籠與藤蔓依棧橋所在位置的雜湊隨機變化）在軌道改變時由 `planSupports()` 規劃、`supportBatches()` 一次建成自己的小 `BlockMesh::Arena`，每個 pass 畫同一份（`supportsPacked()` 把同一份打包成記憶體裡的網格給 Vulkan，步驟 10a）；會動的景物由 `movingPacked()` 算成世界座標的網格，OpenGL 用 vertex array 畫、Vulkan 每幀上傳（步驟 10b）；棧橋燈籠的暖光由 `supportBatches()` 直接寫進同一座棧橋的頂點（不經光照烘焙）。軌道旁樹林的燈籠是世界裡的燈籠方塊，由 `hangForestLanterns()` 在烘焙暖光（`spreadGlow()`）之前吊在樹冠下；棧橋燈籠的光（`TrestleFrame::warmAt()`）依面朝向加權，背對燈籠的面不受光；沙灘靠海處的低亮度燈籠由 `hangShoreLanterns()` 立在柵欄柱上（燈籠的 `level` 為 1，`spreadGlow()` 給較弱的暖光 11，一般燈籠是 14）。雲只有天空 shader（`PostEffects`）畫的雲層，沒有方塊雲。 |
| `src/World/LandBuild.h` | 生成島的步驟（namespace `Land`），一類一個檔：`LandTerrain.cpp`（地面、熔岩、河、瀑布、池、浮島、挖開軌道）、`LandVillage.cpp`（村莊與建築共用的零件）、`LandBuildings.cpp`（城堡、燈塔、橋、營地、農田、神殿）、`LandTrees.cpp`（單棵樹）、`LandPlants.cpp`（哪裡長什麼、動物）、`LandLight.cpp`（光照烘焙、燈籠）；`LandScenery.cpp` 的 `buildScenery()`、`buildFlat()` 依序呼叫。`LandGrid.h/.cpp` 是格子、方塊與植物種類、淨空，`LandShape.h/.cpp` 是地勢（`siteAt()`）。 |
| `src/World/LandMesh.h` | 把格子變成面：方塊與植物在 `LandMesh.cpp`，水與熔岩在 `LandFluidMesh.cpp`。 |
| `src/World/LandScene.h` | `LandWorld` 自己的資料（`Scene`、`Supports`），給它分在幾個檔的成員函式：`LandWorld.cpp`（執行緒、存檔、上傳、繪製）、`LandMoving.cpp`（會動的景物）、`LandSupports.cpp`（木棧橋）。 |
| `src/World/LandTerrain.cpp`、`LandFluidMesh.cpp` 的熔岩河 | 熔岩河（`traceLava()`）從火山口裡的熔岩湖出發，在湖面高度切開火山口邊緣；`slopeLava()` 把每格岩漿的高度存在頂格的 `Grid::level`（200 分之幾格，0 是整格，湖面 0.9），同一層的一段由上往下斜，接上低一層的下一段。`lavaCorner()` 取格點四周高度相近（相差 2.5 格內）的岩漿表面平均，往低處或空處的邊緣彎下 0.3 格；`lavaFill()` 是一欄岩漿在格點的絕對高度，所有共用這個點的面都用它，接得分毫不差。斜面凹下去的地方，河下再填 1–2 格岩漿。側面（岩漿自己的與河岸方塊的）由 `addSidePart()` 沿岩漿表面的直線精確切開，跨層處分段，再往表面下多伸 0.04 格（`kLavaSkirt`）蓋住接縫；`LavaSeamCheck` 確認岩漿附近每個面的邊都接上別的面或藏在岩漿下。岩漿的天空光取表面上方那格；`AdvancedLighting` 與 `sun.frag` 讓自發光方塊少受陽光，背光側面不比表面暗。 |
| `src/World/WorldSave.h` | 島與海床網格的存檔（`data/saves/*.world`，run-length 編碼），key 是生成程式的建置時間與網格尺寸。 |
| `src/World/CellQueue.h` | 光照 flood fill 用的單一 vector 佇列（取代 MSVC Debug 下很慢的 `std::deque`）。 |
| `src/World/LandTextures.h/.cpp` | 島嶼方塊與植物的程序貼圖。 |
| `src/World/Mobs.h/.cpp` | 島上的羊、豬、牛、雞、蜜蜂、鸚鵡、山羊、熔岩行者、熊貓與青蛙：照方塊遊戲模型以像素為單位的方塊與其貼圖配置（box UV）、內建皮膚與上傳；`quads()` 不碰 OpenGL，照給的矩陣產生世界座標的四邊形（腿依步伐擺動），皮膚轉成 2 的冪次正方形，直式圖右側補透明，青蛙圖佔左上角每軸的 3/4，標準尺寸逐像素保留（`square()`）；由 `MobsCheck` 測試模型每一面都落在皮膚上、四邊形的位置與貼圖座標。 |
| `src/World/OceanWorld.h/.cpp` | 海底的對外介面：建造執行緒、存檔、繪製。光照烘焙（`spreadGlow()`）有兩層方塊光：水晶與燈的冷光（`glow`），以及海鞘的光（`warm`，名稱沿用舊版；光照 shader 上成貼著海鞘冷白、往外轉青綠），兩層都寫進存檔；頂點的第三個 extra 存較強的那一層（方塊面整面取同一層，避免面中央內插經過 0 形成暗帶；海鞘不被自己的光照亮），海鞘光存成負值，由光照 shader 依正負分別上色。不需 OpenGL 的部分給 Vulkan 用（步驟 8c）：`takePacked()` 交出打包好的分塊、`pictures()` 給每個貼圖編號的圖、`seaLife(time, pictures)` 交出海中生物的方塊（矩陣、角、顏色、發光；穿材質包的圖時加圖號與 box UV，依圖排好），OpenGL 也吃這些。材質包有魚、海龜、魷魚或海豚的圖時（`lifePictures()`），那種生物改用 `SeaCreatures` 的模型穿上圖，否則維持純色方塊。OpenGL 的生物由 `lifeVertices()` 在 CPU 轉成世界座標，放進一個 vertex buffer，每張圖一次 `glDrawArrays`，同一幀只算一次；和遊戲一樣不剔除背面，鰭有 0.1 遊戲像素的厚度；不畫進陰影。`draw()` 的 `clipBelowY`：倒影 pass 略過整塊在水面以下的分塊，生物只在露出水面時畫。見 [ADR 0025](adr/0025-sea-life-in-one-draw.md)、[ADR 0026](adr/0026-sea-life-in-texture-pack-pictures.md)。 |
| `src/World/SeaBuild.h/.cpp` | 生成海底的步驟（namespace `Sea`）：`SeaTerrain.cpp`（海床、岩石、珊瑚礁）、`SeaRuins.cpp`（入水閘門、出水引導燈柱、遺跡、沉船、水晶廳）；`SeaBuild.cpp` 挖開軌道、種植物、烘焙光照，`buildWorld()` 依序呼叫。`SeaGrid.h/.cpp` 是格子與海床高度，`SeaMesh.h/.cpp` 是面，`SeaTextures.h/.cpp` 是貼圖。 |
| `src/World/SeaLife.h/.cpp` | 海中生物與演出共用的方塊畫筆（`Life`）、圖號，以及 `OceanWorld::seaLife()`、`lifePictures()`。 |
| `src/World/ReefFish.h/.cpp` 的 `theReef()` | 珊瑚礁的魚怎麼游：在建海洋世界的執行緒裡（`OceanWorld::Build::run()` 最後，載入畫面還在時）照 `buildWorld()` 再建一次海底（地形、岩石、礁石、遺跡、沉船、閘門與軌道開挖，不含光照），算出每格魚要保持在上方的高度（方塊頂、列車通道，取自己與周圍 8 格最高的），再替每隻魚（各自單獨游，`ReefFish`）走出一條 48 個路點、隨機轉彎、避開淺處與陸地的封閉路線，磨圓轉角後切成每 1 單位一點，每點事先算好游的高度（坡度有上限、魚的中心至少在水面下一格）與兩側可擺動的空間（整條每點檢查一次，繞一圈至少一分鐘）。之後每幀只沿這些點內插（Catmull-Rom）算位置。所以 `seaLife()` 仍是不需實例的靜態函式，OpenGL 與 Vulkan 拿到同樣的魚。見 [ADR 0026](adr/0026-sea-life-in-texture-pack-pictures.md)。 |
| `src/Render/Common/BlockMesh.h/.cpp` | `LandWorld` 與 `OceanWorld` 的分塊 mesh：頂點壓成 44 bytes（法線與顏色用 byte；顏色的 alpha 比滿值少一階表示樹葉與植物，光照 shader 讓光透過它們），每種材質一段，以 `GL_QUADS` 畫，畫完把目前的顏色、法線與材質座標設成最後一個頂點的值。每段可帶特殊材質標記（`Materials::tag()`），同一張貼圖、標記不同時分開畫，換標記時以 `glMultiTexCoord1f(GL_TEXTURE2, …)` 設成目前的屬性。一個世界的 mesh 放在同一個 `Arena`，每個 pass 依材質用 `glMultiDrawArrays` 畫看得到的分塊（怎麼分組依顯示卡而定，見 `drawWindow()`）。沒有鏤空的貼圖改用不含 `discard` 的光照 program（`setCutoutPrograms()`，[ADR 0028](adr/0028-lighting-without-discard.md)）。`Faces::CullSolidBacks` 剔除沒有鏤空的貼圖的背面，正面依矩陣而定（[ADR 0029](adr/0029-cull-solid-backs.md)）。`pack()` 與 `Arena::plan()` 不需 OpenGL，由 `BlockMeshCheck` 測試。燈光是簡單的固定管線燈光時改用自己的 shader（`fixedLights()`，3e 起含頭燈 `Spot`）。見 [ADR 0017](adr/0017-block-meshes-in-vertex-buffers.md)、[ADR 0018](adr/0018-one-buffer-per-world.md)。 |
| `src/World/WorldShape.h/.cpp` | 世界尺寸、放大倍率與海岸線（陸地、海底與海面海岸線 SDF 共用）。 |
| `src/World/WaterFlow.h/.cpp` | 方塊遊戲式的水流擴散規則。 |
| `src/Render/Common/Frustum.h/.cpp` | 從目前矩陣取出視錐平面，做分塊剔除。 |
| `src/App/SceneClock.h` | 場景自己的時間：會自己動的東西（海、雲、雨、動物、煙）都用 `TrainView::animationTime()`，也就是 `scene()`；`Freeze Time`（`T`）開著時停住，關掉後從同一刻繼續。相機與改設定後的緩動用 `real()`，不會停。`TrainWindow::run()` 每圈把 `SceneSettings::frozen` 交給它，列車也只在沒停住時前進；`SceneClockCheck` 直接測。 |
| `src/App/FramePacer.h/.cpp` | 幀率上限（Video Settings > Max FPS：30、60、90、120、144、Display）：`wait(now)` 是離下一幀可畫還有幾秒，`drew(now)` 把下一幀排在上一個排定時間的一個週期後（晚一點畫也維持均勻節奏），落後超過一個週期或提前畫（拖曳視窗時的 `WM_PAINT`）時從現在算起（不連畫補幀，也不越推越遠）。只算時間，`FramePacerCheck` 直接測；見 [ADR 0035](adr/0035-frame-rate-cap.md)。 |
| `src/World/PixelArt.h/.cpp` | 程序貼圖的雜湊、繪圖與上傳輔助函式。上傳時記下哪些貼圖沒有半透明以下的 texel（`solid()`、`uploadedSolid()`；換 context 時 `forgetUploads()` 清掉），給 `BlockMesh` 選光照 program。 |
| `src/World/TexturePack.h/.cpp` | 找出並開啟材質包，對照方塊名稱、染色並交出貼圖；`entityPicture()` 交出 `entity/` 資料夾裡的動物（`Mobs`）與魚、海龜（`OceanWorld::lifePictures`）的圖；PNG 以 stb_image 解碼。 |
| `src/World/ZipArchive.h/.cpp` | 讀取 zip 目錄，以自己的 DEFLATE 解碼器解壓。 |
| `src/App/Folders.h/.cpp` | 遊戲內清單用的資料夾工具：列出某副檔名的檔案（不分大小寫排序）、Windows 能不能用這個檔名、補副檔名、建立資料夾、用檔案總管打開資料夾、把拖進視窗的檔案或資料夾複製進來（同名不同內容時取名 `loop (2).txt`）；由 `FoldersCheck` 測試。見 [ADR 0011](adr/0011-in-game-track-list-and-notices.md)、[ADR 0013](adr/0013-drop-files-on-the-window.md)。程式裡的路徑一律是 UTF-8：`main()` 把命令列轉成 UTF-8，檔案以 `Utilities/Utf8File.H` 的 `openUtf8()` 開啟（Windows 上用寬字元），中文檔名的軌道也能存讀。 |
| `src/App/TouchpadGestures.H/.cpp` | （只在 Windows）Raw Input 讀精準觸控板的手指座標；Direct Manipulation 接手手勢並作為備援。Linux 的觸控板捲動經 GLFW 的 scroll 事件（整格）。 |
| `src/Utilities/SystemGL.h` | 系統的 OpenGL 1.1／GLU 標頭：Windows 是 `windows.h` + `GL/GL.h`、`GL/GLU.h`，Linux 是 Mesa 的 `GL/gl.h`、`GL/glu.h`。見 [ADR 0033](adr/0033-linux-build.md)。 |
| `src/Utilities/TwoFingerGesture.*` | 兩指位移與張開比例的 1-euro 濾波與起動門檻。 |
| `src/Utilities/Input.H` | 自己的輸入事件 `InputEvent`、`Key::`／`Mod::`／`Mouse::` 常數，以及相機用的 `Viewport` 介面。 |
| `src/Utilities/GlfwInput.H/.cpp` | 把 GLFW 的按鍵（依實體位置）、滑鼠鍵、游標、滾輪與焦點 callback 轉成 `InputEvent`，自己記錄按住的鍵與雙擊；由 `GlfwInputCheck` 測試。 |
| `src/Utilities/Platform.H`、`PlatformLoop.cpp` | 計時器與事件迴圈（`platform::addTimeout()`、`processPending()`、`wait()` 等）：自己的 timer 清單，事件由 `setEventPump()` 設定的 GLFW pump 取得。見 [ADR 0008](adr/0008-own-input-and-timer-layer.md)。 |
| `src/Utilities/ArcBallCam.*` | World 相機；以 `platform::` timer 分攤滾輪縮放。`matrices()` 算出 projection 與 view（`setProjection()` 只把它們交給 OpenGL）。 |
| `src/Utilities/FlyCam.*` | Fly 觀察者相機；`matrices()` 算出 projection 與 view。 |
| `src/Utilities/HeadLook.*` | Train 相機相對於列車的轉頭。 |
| `src/Utilities/Pnt3f.*`、`3DUtils.*` | 三維向量型別與 OpenGL 輔助函式（課程原始碼）。 |

## 事件與更新

- 主迴圈 `TrainWindow::run()`：算出到下一個 timer 的時間，以 `pumpEvents()` 等待事件（`Run` 開著或 Lighting 是 `Shader`、視窗沒有縮小時只等到下一幀可畫：`FramePacer` 依 Video Settings > Max FPS（預設 60，存在 `data/options.txt`）按固定週期排程，選 `Display` 時不等待、每次螢幕能顯示就畫一幀，由 vsync 控制節奏；Windows 在 1/30 秒以內用高解析 waitable timer 和 `MsgWaitForMultipleObjectsEx` 同時等訊息與期限，醒來後以 `glfwPollEvents()` 分派事件。較長等待、計時器不可用或其他平台使用 `glfwWaitEventsTimeout()`，向上取整到整毫秒，不會因截成 0 ms 而空轉；自動模式（截圖、`--benchmark`）不設上限），執行到期的 `platform::` timer，需要時才重畫（`TrainView::needsDraw()`）並交換緩衝區。視窗被拖曳或縮放時 Windows 停在自己的迴圈裡，由 refresh callback 重畫。
- 介面是即時模式：`TrainView::draw()` 畫完場景後呼叫 `TrainWindow::drawInterface()`，`GameMenu::draw()` 在同一幀畫出並處理按鈕；滑鼠事件在幀之間以 `Gui::feed()` 送入，按下的動作在下一幀生效。選單或 callback 直接修改 `TrainWindow::settings` 與 `m_Track`，再呼叫 `damageMe()` 要求重畫。
- `Run` 開啟時，主迴圈每幀以「距上一幀的秒數 × 30」步呼叫 `advanceTrain()`（速度設定是每 1/30 秒一步的距離，所以任何 fps 下速度相同；一幀最多算 0.25 秒）；`Step Back`／`Step Forward` 以正負方向呼叫同一函式。
- `ArcLength` 開啟時，`advanceByArcLength()` 沿參數小步前進、累加歐氏距離，每次呼叫即時計算；關閉時直接改變 `trainU`，所以世界空間速度會隨區段長度變化。
- 光影動畫（水、雲、植物、雨）依時間計算，Lighting 是 `Shader` 時每幀重畫。
- 世界在背景執行緒建造。OpenGL：`TrainView::draw()` 先呼叫 `worldReady()`，它對目前要畫的島與（`Water` 開、Lighting 是 `Shader` 時）海床呼叫 `prepare()`。第一次呼叫時各開一條 `std::thread` 生成網格並逐塊產生頂點；display list 只能在主執行緒建立，所以 `prepare()` 每幀最多花約 30 ms 編譯已完成的塊，其餘時間畫載入畫面，並以 timeout 約每 1/30 秒重畫，直到全部完成。光照與後製的 shader 也在這時一幀編一個（`readyShaders()`）。
- Vulkan 的世界整個在一條載入執行緒上準備好（`VulkanGame::loadWorld()` → `VulkanScene::load()`：pipeline、貼圖、上傳，到第一幀需要的圖），視窗的執行緒只畫載入畫面；兩邊共用的佇列由 `VulkanRenderer::m_queueLock` 保護，`runNow()` 可在任何執行緒呼叫（見 [ADR 0038](adr/0038-worlds-load-on-a-thread.md)）。
- 新增控制點（快捷欄 `7`、`Shift` + `D`）先進入放置模式，`TrackInsert::pick()` 找滑鼠附近的軌道參數，點下時 `insertAt()` 插點並進入拖曳。Fly 相機在滑鼠鎖定且 `Edit` 開啟時是建造狀態（`PointEditor::flyBuilding()`）：左鍵刪準心對到的點、中鍵或 `C` 選取、右鍵在準心前方放點；`G` 以 `beginCarry()`／`updateCarry()` 讓點跟著視角移動。
- 修改控制點的每條路徑（新增、刪除、`Load`、`Reset`、`Grand Tour`、R±X／Z、X／Y／Z 微調、拖曳與 `G`／`R`）都先存 `TrackHistory` 快照；拖曳只在點真的改變時才存入。
- 相機的平滑、按住按鍵移動與觸控板慣性都走 `platform::` timer，依實際經過時間計算，與幀率無關。
- 滑鼠與鍵盤事件：GLFW callback 經 `GlfwInput` 轉成 `InputEvent`，`GameMenu::input()` 先看（Esc、F1、`1`–`9`、`P`、`[`／`]`，選單開著時吃掉全部事件，打字與 Backspace 給 `Save Track` 的名稱欄、Enter 等於 `Load`／`Save`／`OK`／`Yes`，快捷欄上按下的滑鼠也歸它），沒用到才交給 `TrainView::handleInput()`；相機、控制點編輯與 Train 轉頭的處理函式只吃 `InputEvent`。Esc 在移動、傾斜或放置控制點時先交給 `TrainView` 取消。F11 在 `TrainWindow::keyCallback` 就處理（任何畫面都有效，按住不會連續切換）：`setFullscreen()` 只記下要求，迴圈在處理完事件後才把視窗改成無邊框、蓋滿視窗所在的螢幕（原生解析度，不用 `glfwSetWindowMonitor()`，見 ADR 0019），或回到有邊框與記下的視窗位置、大小與最大化；新的 framebuffer 大小照常經 size callback 交給 `TrainView::resize()`，介面每幀依視窗大小重新排版。`Lighting` 的 `Fullscreen` 開關走同一個 `setFullscreen()`。
- 全螢幕與 Windows 鍵：全螢幕是一般的無邊框視窗（`GLFW_DECORATED` 關、`SetWindowPos` 到螢幕範圍且高 1 像素，不是最上層），所以失去焦點時留在原處、不縮小也不蓋住前面的視窗，開始功能表蓋上來時畫面也不會黑。Windows 鍵：迴圈每一輪以 `TrainWindow::locksWindowsKey()`（`Controls` 的 `Lock Windows Key` 開著〔`KeyBinds::lockWindowsKey`，存在 `data/keybinds.txt`〕、視窗有焦點、畫面是場景不是載入畫面、選單沒開、不是自動化執行）呼叫 `WindowsKeyHook::update()`，第一次為真時在專用執行緒掛上 `WH_KEYBOARD_LL`（主迴圈忙時 hook 不會逾時被系統拿掉），之後由 atomic 決定吃不吃；hook 經 `WindowsKeyGate` 吃掉左右 Windows 鍵（放開跟按下走同一邊），其他鍵照常傳下去（見 [ADR 0019](adr/0019-windows-key-while-playing.md)）。
- 自動模式（`--doctor`／`--screenshot`）：`main()` 先以 `TrainWindow::applyOptions()` 設定場景（軌道檔先經 `checkTrackFile()`，壞檔直接失敗、不跳對話框），`TrainView::draw()` 畫完 `drawFrame()` 後呼叫 `finishAutomatedFrame()`。`--doctor` 在第一幀就回報；`--screenshot` 只計算真正畫出場景的幀（`frameShowsScene`，載入畫面不算），達到指定幀數才讀回畫面、寫 PNG、印出 `PASS`／`FAIL` 行與場景出現所花的秒數，再關閉視窗讓 `TrainWindow::run()` 返回。自動模式不畫快捷欄與按鍵提示。300 秒內場景沒有出現也算失敗。結束碼：0 通過、1 檢查失敗、2 命令列錯誤。

## 跨模組約定

改動下列任一項時，要同時檢查所列的其他模組與測試。

**座標與樣條**
- 世界座標 Y 軸朝上；列車模型本地 +Z 是車頭方向。
- `trainU` 是樣條參數，不是距離；每個整數區段對應一個控制點區段，依控制點數回繞成閉環。少於 4 點時位置回傳原點，編輯操作會維持至少 4 點。
- Linear、Cardinal（Catmull-Rom）與 B-spline（預設）共用參數週期與閉環索引。
- `evaluateTangent()` 以 `u ± 0.001` 差分估算；`makeTrackFrame()` 以世界上方協助建立方向框架，車體、鐵軌與 Train／Chase 相機共用。遇到完整翻轉的軌道，側向會突然翻轉，屆時要改用平行傳輸框架。
- 列車方向由切線決定；`ControlPoint::orient` 會存檔，但目前不參與計算。

**相機**
- 所有透視相機共用 `FOV` 滑桿（選單 `Camera`）的視角（`SceneCameras::setFieldOfView()`），所以切到 Fly 時直接沿用上一幀的 modelview 矩陣，畫面不跳動；上一幀是 Top 時改從 `topViewCentre()` 上方往下看。
- GLFW 的按鍵碼代表實體位置（美式配置的名稱），視窗的輸入法一律關閉，所以中文輸入法或其他鍵盤配置下按鍵位置仍有效。編輯鍵由 `EditKeys::forKey()` 決定，不能與飛行鍵衝突（`EditKeysCheck`）。
- 滾輪要保留原始位移與觸控板捏合時系統加上的 Ctrl，所以 `TrainWindow` 以視窗程序 subclass 先把 `WM_MOUSEWHEEL`／`WM_MOUSEHWHEEL` 交給 `TrainView::systemWheel()`，沒用到才給 GLFW。觸控板的設計見 [ADR 0003](adr/0003-touchpad-direct-manipulation.md)。

**場景與列車淨空**
- `Grand Tour` 的控制點以最初的座標寫在 `GrandTour.cpp`，取用時乘上 `WorldShape::kScale`（水平）與 `kLift`（海面以上高度）。
- 陸地與海底都沿 `rideSamples()` 的三種樣條挖出淨空；`LandWorld::rideObstructions()`、`waterNearRide()` 與 `OceanWorld::rideObstructions()` 以正式 `CTrack` 檢查，對應測試是 `LandRideClearanceCheck` 與 `OceanRideClearanceCheck`。新增景物必須避開淨空。
- 海岸線由 `WorldShape::inland()` 決定，陸地與海底共用，兩邊才會吻合。
- 海洋生物與會動的景物，位置都是時間的函數，不保存狀態。
- 世界存檔的 key 由影響該世界的每個原始檔的編譯時間組成（`Land::buildStamps()`、`Sea::buildStamps()`，加上 `WorldShape` 等共用檔的 `buildStamp()`）：重新編譯生成程式就會重新生成，檔案損壞或格式不符時當作沒有存檔。新增會影響生成的檔案時，加一個 `…Stamp()` 並寫進 `buildStamps()`，否則改了它仍會讀到舊世界；`check.ps1` 檢查有沒有漏。存檔先寫 `.tmp` 再改名。

**繪製**
- 島與海床以 16×16 欄為一塊，各自編成 display list；`Frustum` 用當下的矩陣剔除，所以陰影與反射 pass 也只畫自己看得到的塊；陰影 pass 每層各畫一次（`AdvancedLighting::shadowCascades()`）。
- 倒影 pass 的光照 shader 丟掉水面以下的像素（`LightingFrame::clipBelowY`），`renderAdvancedFrame()` 同時把水面高度放進 `SceneCallbacks::clipBelowY`，景物可以略過整個在水面以下的東西（目前是 `OceanWorld::draw()`）；結果和全畫一樣，`SeaParityCheck` 與 Vulkan（全畫）比對。新景物要在倒影裡略過東西時，只能略過整個低於這個高度的部分（例如會往上擺動的頂點要算進包圍盒）。
- 顯示清單綁定貼圖名稱：換材質包時只改寫貼圖內容（`PixelArt::uploadInto()`），不重建島嶼。
- 場景中的每種方塊與植物都要對應到材質包對照表裡的方塊名稱；只有生物、雲、熱氣球、鐵軌與列車維持程式自己的顏色。小構件（樓梯、半磚、柵欄、燈籠等）放在植物格，見 [ADR 0006](adr/0006-building-parts-in-plant-cells.md)。材質包格式見 [ADR 0005](adr/0005-texture-packs.md)。
- 光照烘焙（天光、發光方塊、ambient occlusion）寫進頂點的 texture unit 1 座標；依朝向的明暗一律由 shader 依法線計算，不寫進頂點顏色，否則會暗兩次。
- 光照 shader 是 GLSL 1.20，直接讀固定管線的 `gl_Vertex`、`gl_Normal`、`gl_Color` 與 texture unit 0，既有的 `glBegin` 繪圖不需修改。shader 或 frame buffer 建立失敗時自動退回固定管線。
- 場景 frame buffer 的 alpha 存「對天空的開放程度」，供濕地反射使用；所以開啟 shader 時植物不能用 alpha test。
- 半透明的水與玻璃最後畫：先寫深度，再在最近的水面混合顏色，不進 shadow map。有後製時，島上的水不在場景裡畫，改由 `PostEffects::drawSurfaceWater()` 在海面之後用海的 shader 畫（`SceneCallbacks::waterLater` 期間 `drawObjects()` 只畫玻璃、略過水；倒影 pass 仍畫貼圖的水）。它要先把整張畫面複製一份，所以只在畫面裡看得到水時才做：每個分塊另記水面自己的範圍（`BlockMesh::bounds()`，加上頂點 shader 晃動的 `kWaterMotion`），`SceneCallbacks::surfaceWaterInView()`（`LandWorld::waterInView()`）沒有任何範圍在視錐裡就整段略過；Vulkan 的 `Drawer::hasLandWater(glClip)` 用同一個範圍，連複製與為它保留的深度都省掉。水與玻璃分開編成兩個 display list，玻璃永遠用混合的方式畫。
- `Scenery` 關閉時改建平坦的編輯用島；固定管線的平面陰影只在這個模式使用。

## 軌道檔

第一行是控制點數（4–65535），之後每行是 `x y z`，或 `x y z orientX orientY orientZ`；未提供方向時使用 `(0, 1, 0)`。
載入後 `trainU` 歸零。格式變更必須維持舊檔可讀，`TrackRoundTripCheck` 以正式讀寫函式驗證；備份與還原流程見 [維運文件](operations.md)。

## 擴充方向

目前 `TrainWindow` 只持有一條 `CTrack`，`TrainView::drawStuff()` 直接列出要畫的東西。加入多條軌道或其他遊樂設施前，建議先把世界狀態從視窗移出（例如 `ParkWorld` 持有軌道、設施與景物集合），每種設施各自實作 `update(dt)` 與 `draw(renderPass)`，不要把特定設施的邏輯塞進 `TrainView`；速度也應改用實際時間差 `dt`。

工程決策見 [ADR 0001](adr/0001-windows-quality-gates.md)；Clang 工具鏈見 [ADR 0002](adr/0002-clang-cl-build.md)；Visual Studio 版本見 [ADR 0004](adr/0004-any-visual-studio-version.md)；GLFW 視窗與 Esc 選單見 [ADR 0010](adr/0010-glfw-window-and-game-menu.md)；遊戲內的軌道清單、提示與 stb_image 見 [ADR 0011](adr/0011-in-game-track-list-and-notices.md)；移除 FLTK 見 [ADR 0012](adr/0012-remove-fltk.md)；把檔案拖進視窗見 [ADR 0013](adr/0013-drop-files-on-the-window.md)。
