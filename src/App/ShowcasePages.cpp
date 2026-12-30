/************************************************************************
     File:        ShowcasePages.cpp

     Comment:     See ShowcasePages.h. The numbers are those of the code
                  and of docs/tech-document.md; change them together.

*************************************************************************/

#include "ShowcasePages.h"

#include <algorithm>

#include "Track.H"
#include "Ui/HanFont.h"
#include "Ui/PixelFont.h"
#include "WaterWaves.h"

namespace
{
using namespace ShowcasePages;
using S = SceneSettings;
using G = GraphicsSettings;

void nothing(S &)
{
}
template <int Type> void spline(S &s)
{
    s.spline = Type;
}
template <int Times> void smooth(S &s)
{
    s.smoothTrain = Times > 0;
    s.smoothLevel = Times > 0 ? Times : 1;
}
void cage(S &s)
{
    smooth<2>(s);
    s.showCage = true;
}
template <WaveModel Model> void waves(S &s)
{
    s.waves = static_cast<int>(Model);
}
template <int Style> void style(S &s)
{
    s.style = Style;
}
template <int Hour> void hour(S &s)
{
    s.timeOfDay = static_cast<float>(Hour);
}
template <G::Preset To> void preset(S &s)
{
    s.graphics.apply(To);
}
template <int Level> void shadows(S &s)
{
    s.graphics.shadows = Level;
}
void rays(S &s)
{
    if (!s.graphics.shadowsOn())
        s.graphics.shadows = G::ShadowsHigh;
    s.graphics.rayShadows = s.graphics.rayReflections = s.graphics.rayLight = true;
}

Place chase(float hour, float u, float turn = 0.0f, float until = 0.0f)
{
    Place place;
    place.hour = hour;
    place.u = u;
    place.turn = turn;
    place.until = until;
    return place;
}
Place train(float hour, float u, float turn = 0.0f, float until = 0.0f)
{
    Place place = chase(hour, u, turn, until);
    place.camera = CameraView::Train;
    return place;
}
Place fly(float hour, float x, float y, float z, float yaw, float pitch)
{
    Place place;
    place.camera = CameraView::Fly;
    place.hour = hour;
    const float pose[5] = {x, y, z, yaw, pitch};
    for (int i = 0; i < 5; ++i)
        place.fly[i] = pose[i];
    return place;
}
Place stones(Place place)
{
    place.stones = true;
    return place;
}
Place show(float from, float to)
{
    Place place;
    place.cue = from;
    place.cueEnd = to;
    return place;
}

const char kTrack[] = "軌道與列車";
const char kWater[] = "水面";
const char kLight[] = "光影";
const char kAdvanced[] = "進階渲染";
const char kWorld[] = "世界與動畫";

std::vector<Page> make()
{
    return {
        // --- the track and the train ---
        {kTrack,
         "三種樣條曲線",
         "控制點接成閉合迴圈，每一段由前後四個控制點決定。\n"
         "Linear 只有 C0，轉角是尖的；Cardinal 是 C1，會通過控制點；"
         "B-Spline 是 C2，曲率也連續，列車轉彎最平順，但不通過控制點。",
         "B-Spline：\np(t) = [(1-t)³ P₀ + (3t³-6t²+4) P₁\n + (-3t³+3t²+3t+1) P₂ + t³ P₃] / 6",
         "Track.cpp evaluatePosition()",
         fly(15.0f, 30.0f, 150.0f, -50.0f, 230.9f, -22.2f),
         [](S &s) { s.edit = true; },
         {{"Linear", spline<TRACK_SPLINE_LINEAR>},
          {"Cardinal", spline<TRACK_SPLINE_CARDINAL>},
          {"B-Spline", spline<TRACK_SPLINE_BSPLINE>}},
         2},
        {kTrack,
         "弧長參數化",
         "參數 u 走一樣多，實際距離不一樣長：控制點疏的地方會衝快，密的地方變慢。\n"
         "先把每段切細、累加弦長做成 (u, s) 對照表，再用二分搜尋反查「走了 s 的 u 在哪裡」，"
         "列車就能等速前進，枕木間距也完全相同。",
         "s(u) = ∫ |p'(u)| du，再反查 u(s)",
         "TrackRenderer.cpp TrackArcTable",
         chase(15.0f, 44.0f, 0.0f, 52.0f),
         [](S &s) {
             s.run = true;
             s.speed = 1.2f;
         },
         {{"By u", [](S &s) { s.arcLength = false; }},
          {"By length", [](S &s) { s.arcLength = true; }}},
         1,
         Needs::Nothing,
         Live::Speed},
        {kTrack,
         "自適應細分",
         "軌道要切成小段才能畫。固定切法不管直線或急彎都切 48 段，直線浪費、急彎不夠。\n"
         "自適應切法遞迴二分：中間三點離弦超過 0.02 單位，或轉角超過 2 度，就再切一半，最多 9 層。"
         "畫面上的點就是取樣點。",
         "",
         "TrackSampling.cpp、ADR 0020",
         chase(15.0f, 44.0f),
         [](S &s) { s.showSamples = true; },
         {{"Fixed", [](S &s) { s.adaptiveTrack = false; }},
          {"Adaptive", [](S &s) { s.adaptiveTrack = true; }}},
         1,
         Needs::Nothing,
         Live::Samples},
        {kTrack,
         "鋼軌：掃掠建模",
         "鋼軌是一個真實鐵軌的斷面（軌頭、軌腰、軌底）沿著曲線掃出來的。"
         "每個取樣點用前進方向 F 建立正交框架，把斷面放上去，再把相鄰斷面接成四邊形。\n"
         "貼圖座標用弧長，所以轉彎處不會拉長變形。",
         "S = normalize(Fz, 0, -Fx)\nU = F × S\n頂點 = p + x S + y U",
         "TrackRenderer.cpp makeTrackFrame()",
         train(12.0f, 48.0f),
         nothing,
         {}},
        {kTrack,
         "木棧橋：參數化實例",
         "軌道懸空的地方會自動長出木棧橋。程式沿軌道每隔一段往下找地面，"
         "再依高度與生態區決定木種、柱距、斜撐、燈籠和藤蔓。\n"
         "同一套規則換不同參數，所以每一座都不一樣；改了軌道，橋也會跟著重建。",
         "",
         "LandSupports.cpp",
         fly(15.0f, 200.0f, 40.0f, -60.0f, 159.4f, 0.0f),
         nothing,
         {}},
        {kTrack,
         "Catmull-Clark 細分曲面",
         "把方塊礦車和乘客當成控制網格，每次把一個四邊形切成四個，重新計算面點、邊點與頂點，越切越"
         "圓。\n"
         "熔爐的邊加上銳利度 1.5 的摺痕，所以是圓角方塊，不會變成球。Cage 顯示控制網格。",
         "F = 四角平均，E = (兩端 + 兩面點) / 4\nP' = (Q + 2R + (n-3) P) / n",
         "SubdivisionSurface.cpp、ADR 0036",
         chase(15.0f, 44.0f, 150.0f),
         nothing,
         {{"Off", smooth<0>}, {"1", smooth<1>}, {"2", smooth<2>}, {"3", smooth<3>}, {"Cage", cage}},
         2,
         Needs::Nothing,
         Live::Triangles},
        // --- the water ---
        {kWater,
         "Gerstner 波",
         "用 8 組方向與波長都不同的波疊加。每個點不只上下動，也會往波峰靠攏，"
         "所以波峰尖、波谷平，比單純的正弦波更像海。\n"
         "法線由公式直接算出斜率，不需要取鄰點相減。",
         "Δxz = Σ D Q A cos φ\nΔy = Σ A sin φ\nφ = k (D·p) - ω t + φ₀，k = 2π / λ",
         "SeaGlsl.cpp、UnderwaterOptics.h",
         chase(15.0f, 22.0f),
         nothing,
         {{"Gerstner", waves<WaveModel::Gerstner>}, {"Blend", waves<WaveModel::Blend>}}},
        {kWater,
         "高度圖",
         "把課程提供的高度圖序列做成一張 3D 貼圖，x、z 與時間三個方向都能重複。\n"
         "取三層疊加，大小（52、23、9.5 單位）、方向與播放速度都不同，就看不出重複的圖樣。",
         "H(x,z,t) = Σ a (b(A(x,z) + B, αt + β) - 平均)",
         "WaterSurface.cpp、ADR 0021",
         chase(15.0f, 2.0f),
         nothing,
         {{"Height Map", waves<WaveModel::HeightMap>}, {"Blend", waves<WaveModel::Blend>}}},
        {kWater,
         "波動方程",
         "在 GPU 上直接解二維波動方程：1024 × 1024 格，每秒 60 步，每格看上下左右四個鄰居，"
         "兩張貼圖輪流讀寫。\n"
         "丟石頭、列車入水與雨滴都會把一個凸塊加進格子，漣漪就自己擴散。"
         "這頁會自動丟石頭，也可以把滑鼠移到海面按 B。",
         "∂²h/∂t² = c² ∇²h\nh' = h + d (h - h₀) + k (四鄰和 - 4h)",
         "WaterWaves.cpp、waveStep.comp",
         stones(chase(15.0f, 22.0f)),
         nothing,
         {{"Equation", waves<WaveModel::Equation>}, {"Blend", waves<WaveModel::Blend>}}},
        {kWater,
         "反射與折射",
         "Sky：反射與折射方向都只查天空，最便宜，但看不到島。\n"
         "Scene：先把相機對水面鏡射畫一張倒影，再畫水下場景；"
         "海面先在畫面上找反射，找不到才用倒影，最後以 Fresnel 混合。水越深，光被吸收越多。",
         "F = F₀ + (1 - F₀)(1 - cosθ)^5\n吸收 = exp(-σ × 深度)",
         "SeaGlsl.cpp、PostEffects.cpp、ADR 0031",
         chase(12.0f, 22.0f),
         [](S &s) {
             if (s.graphics.waterReflections == G::LevelOff)
                 s.graphics.waterReflections = G::LevelHigh;
         },
         {{"Sky", [](S &s) { s.reflect = 1; }}, {"Scene", [](S &s) { s.reflect = 0; }}},
         1},
        {kWater,
         "焦散與水下光學",
         "海面像一片片透鏡：用波浪的斜率與曲率估計折射光線的聚散，匯聚處變成海底的亮紋。\n"
         "往上看是 Snell 窗，約 97 度的圓錐內看得到天空，外面是全反射。"
         "光柱、海雪與先消失的紅色讓水有深度。",
         "亮度 = 1 / |det J|，J 為折射落點的 Jacobian",
         "UnderwaterOptics.h causticsRgb()",
         train(12.0f, 10.0f),
         nothing,
         {{"Fast", [](S &s) { s.graphics.underwaterFancy = false; }},
          {"Fancy", [](S &s) { s.graphics.underwaterFancy = true; }}},
         1},
        {kWater,
         "下雨與濕地反射",
         "雨不只是雨絲。淋得到雨的地面會慢慢變暗、變滑，低處積出水窪，水窪用螢幕空間反射映出景物；"
         "屋簷和樹下仍是乾的。\n海面的雨滴會加進波動方程，激起真正的漣漪。",
         "",
         "SeaGlsl.cpp kWetFragment",
         chase(15.0f, 44.0f),
         nothing,
         {{"Dry", [](S &s) { s.rain = false; }}, {"Rain", [](S &s) { s.rain = true; }}},
         1},
        // --- light and shadow ---
        {kLight,
         "陰影圖",
         "從太陽的位置畫一次深度，比較每個像素是不是被擋住。\n"
         "近處用一張細圖，外圍用一張粗圖；邊緣以旋轉的螺旋取樣做柔化（PCF）。"
         "粗圖只在太陽或世界改變時重畫，平常直接重用，省下大半時間。",
         "",
         "AdvancedLighting.cpp、ADR 0023",
         chase(15.0f, 44.0f),
         nothing,
         {{"Off", shadows<G::ShadowsOff>},
          {"Low", shadows<G::ShadowsLow>},
          {"High", shadows<G::ShadowsHigh>}},
         2},
        {kLight,
         "SSAO 環境光遮蔽",
         "角落、樹下與方塊接縫照到的天空光比較少，應該暗一點。\n"
         "畫完場景後，每個像素在周圍半球取樣，用深度判斷有多少方向被擋住，再模糊掉雜點、乘回畫面。"
         "關掉後場景會變得平板。",
         "",
         "PostEffects.cpp、ssao.frag",
         fly(14.0f, -110.0f, 30.0f, -215.0f, 213.0f, -20.0f),
         nothing,
         {{"Off", [](S &s) { s.graphics.ssao = G::LevelOff; }},
          {"High", [](S &s) { s.graphics.ssao = G::LevelHigh; }}},
         1},
        {kLight,
         "Bloom 與 God Rays",
         "場景先畫在 HDR 貼圖上，亮度可以超過 1。\n"
         "Bloom 取出很亮的部分，模糊後加回去，太陽與燈就有光暈。"
         "God Rays 從太陽在畫面上的位置往外做徑向模糊，被樹葉和山擋住的地方形成光束。",
         "",
         "PostEffects.cpp、bright.frag、blur.frag",
         chase(6.8f, 22.0f),
         nothing,
         {{"Off", [](S &s) { s.graphics.bloom = s.graphics.godRays = false; }},
          {"On", [](S &s) { s.graphics.bloom = s.graphics.godRays = true; }}},
         1},
        {kLight,
         "天空、雲與日夜",
         "天空沒有貼圖，全部由公式算出：太陽的高度決定漸層、霧色、光的顏色與陰影方向，所以永遠一致"
         "。\n"
         "雲是多層雜訊，影子也會落在地上。晴朗的夜晚有星星與極光，窗戶和燈籠會亮。",
         "",
         "SkyHorizon.h、SunLight.cpp",
         chase(18.0f, 44.0f),
         nothing,
         {{"6:00", hour<6>}, {"12:00", hour<12>}, {"18:00", hour<18>}, {"22:00", hour<22>}},
         2},
        {kLight,
         "特殊材質（PBR）",
         "鋼軌、礦車、金、鑽石、冰各有粗糙度、金屬度與反射率。\n"
         "高光用 GGX 分布、Smith 遮蔽與 Schlick Fresnel；另有透明漆、閃光與薄膜干涉。"
         "Sky 只反射天空，Screen 在畫面上追蹤出旁邊的景物。",
         "f = D(h) G(v,l) F(v,h) / (4 (n·v)(n·l))",
         "Materials.cpp、MaterialOptics.h、ADR 0024",
         train(12.0f, 48.0f),
         [](S &s) { s.graphics.materials = true; },
         {{"Off", [](S &s) { s.graphics.materials = false; }},
          {"Sky", [](S &s) { s.graphics.blockReflections = 1; }},
          {"Screen", [](S &s) { s.graphics.blockReflections = 2; }}},
         2},
        // --- advanced rendering ---
        {kAdvanced,
         "即時光線追蹤",
         "用 VK_KHR_ray_query 在 shader 裡直接射光線，加速結構沿用畫圖的頂點資料。\n"
         "陰影離物體越遠越柔；反射看得到畫面外的東西；間接光讓屋簷下變暗，也把旁邊的顏色反彈過來。"
         "陰影先查陰影圖，只有邊緣才射光線。",
         "",
         "VulkanRays.cpp、ADR 0037、0041",
         fly(14.0f, -110.0f, 30.0f, -215.0f, 213.0f, -20.0f),
         nothing,
         {{"Raster", nothing}, {"Ray Traced", rays}},
         1,
         Needs::RayTracing},
        {kAdvanced,
         "Path Tracing 截圖",
         "時間停住、相機不動時，每一幀換一組隨機光線重畫，再和之前的畫面平均。\n"
         "樣本越多，雜點越少，幾百張後就很乾淨。轉動畫面會重新開始累積。",
         "平均 = 平均 + (新畫面 - 平均) / N",
         "VulkanAverage.cpp、rayPath.frag",
         chase(15.0f, 44.0f),
         [](S &s) { s.frozen = true; },
         {{"Off", nothing}, {"On", [](S &s) { s.graphics.pathTracing = true; }}},
         1,
         Needs::RayTracing,
         Live::Averaged},
        {kAdvanced,
         "非寫實渲染（NPR）",
         "同一個畫面，在後製階段換成不同畫風。\n"
         "Toon 把明暗壓成幾階，再用深度與顏色的落差描邊；Sketch 依明暗疊上鉛筆排線；"
         "Painterly 用 Kuwahara 濾波，取周圍最平坦區塊的平均色，像油畫筆觸。",
         "",
         "PostEffects.cpp、Video Settings > Style",
         chase(12.0f, 22.0f),
         nothing,
         {{"Natural", style<0>}, {"Toon", style<1>}, {"Sketch", style<2>}, {"Painterly", style<3>}},
         1,
         Needs::OpenGL},
        {kAdvanced,
         "OpenGL 與 Vulkan",
         "同一個遊戲有兩套繪圖後端，場景資料與大部分 shader 共用一份原始碼，"
         "自動測試會逐像素比對兩邊的畫面。\n"
         "Vulkan 自己管理記憶體、同步與多幀並行，也才有光線追蹤、DLSS 與 Frame Generation。"
         "開不起來時會自動退回 OpenGL。",
         "",
         "VulkanRenderer.cpp、ADR 0022、0043、0044",
         chase(15.0f, 56.0f),
         nothing,
         {},
         0,
         Needs::Nothing,
         Live::Renderer},
        {kAdvanced,
         "效能技巧",
         "整個世界放進一個 vertex buffer，依材質一次畫完；RTX 筆電從 118 提升到 195 fps。\n"
         "看不到的分塊先剔除，陰影與雲的結果跨幀重用，倒影降解析度，不透明方塊不用 discard。"
         "左邊是 F3 效能畫面，切換畫質看每個階段的時間。",
         "",
         "BlockMesh.cpp、Frustum.cpp、ADR 0015 到 0032",
         chase(15.0f, 44.0f),
         nothing,
         {{"Classic", preset<G::Preset::Classic>},
          {"Low", preset<G::Preset::Low>},
          {"Medium", preset<G::Preset::Medium>},
          {"High", preset<G::Preset::High>},
          {"Ultra", preset<G::Preset::Ultra>}},
         3,
         Needs::Nothing,
         Live::Performance},
        // --- the world and what moves in it ---
        {kWorld,
         "程序生成的世界",
         "整座島由程式產生，大約一千萬格方塊：雜訊決定高度，再依位置分成雪山、峽谷、火山、"
         "竹林、櫻花林與海床。\n"
         "軌道先走一遍，把列車會經過的空間挖空，所以隧道一定過得去。"
         "生成在背景執行緒，完成後存檔，下次直接讀取。",
         "",
         "LandTerrain.cpp、WorldShape.cpp、ADR 0038",
         fly(15.0f, -120.0f, 190.0f, 260.0f, 24.0f, -30.0f),
         nothing,
         {}},
        {kWorld,
         "海底生態",
         "魚群、海龜、水母與鯨魚都由小方塊組成，大約六千個。\n"
         "每個方塊只存一個矩陣與顏色，Vulkan 用 instancing 一次畫完，不必逐隻呼叫。"
         "魚頭朝游動方向，尾巴依時間擺動；換材質包時也會換上對應的圖。",
         "",
         "SeaLife.cpp、SeaCreatures.cpp、ADR 0025",
         chase(12.0f, 4.5f),
         nothing,
         {}},
        {kWorld,
         "粒子：火山噴發",
         "每顆粒子的發射時間、方向、速度與大小都由編號算出，位置用拋體公式直接求得，不需要逐幀累加"
         "。\n"
         "因此可以跳到任何時間，結果都一樣。熔岩越高越小，冷卻後變暗，落回湖面再濺起小水花。",
         "p(t) = p₀ + v t - ½ g t²",
         "TourSparks.cpp craterBurst()",
         show(31.6f, 34.2f),
         nothing,
         {}},
        {kWorld,
         "巨龍與運鏡",
         "巨龍由方塊組成，翅膀、脖子與尾巴依時間軸擺動，會撞碎石拱再飛越列車。\n"
         "整段演出共用同一個時間軸，鏡頭在車頭與追車視角之間平滑轉換。"
         "車速由位能與動能決定：下坡加速、上坡變慢，彎道另有側向加速度上限。",
         "v² = v₀² - 2 g Δh（另加牽引與阻力）",
         "TourDragon.cpp、TourShow.cpp",
         show(40.3f, 42.6f),
         nothing,
         {}},
        {kWorld,
         "煙火與海面倒影",
         "煙火先拖著尾巴上升，閃一下後爆開，有球形、五角星與扇形。"
         "每顆火花各有壽命，最後閃爍熄滅。\n"
         "它們是場景的一部分，所以海面會映出倒影，也會產生光暈。",
         "",
         "TourSparks.cpp tourSparks()",
         show(105.5f, 113.0f),
         nothing,
         {}},
    };
}
} // namespace

const std::vector<ShowcasePages::Page> &ShowcasePages::all()
{
    static const std::vector<Page> pages = make();
    return pages;
}

ShowcasePages::Place ShowcasePages::contents()
{
    return fly(15.0f, -120.0f, 190.0f, 260.0f, 24.0f, -30.0f);
}

SceneSettings ShowcasePages::base(const SceneSettings &own)
{
    SceneSettings s;
    s.graphics = own.graphics;
    s.graphics.lighting = true;
    s.graphics.rayShadows = s.graphics.rayReflections = s.graphics.rayLight = false;
    s.graphics.pathTracing = false;
    return s;
}

SceneSettings ShowcasePages::settings(const SceneSettings &own, const Page &page, int choice)
{
    SceneSettings s = base(own);
    s.camera = page.place.camera;
    s.timeOfDay = page.place.hour;
    page.prepare(s);
    if (choice >= 0 && choice < static_cast<int>(page.choices.size()))
        page.choices[static_cast<size_t>(choice)].apply(s);
    if (page.place.cue >= 0.0f)
        s.run = true;
    s.graphics.detailChanged();
    return s;
}

int ShowcasePages::Lines::height() const
{
    int count = 0, gaps = 0;
    for (const auto *part : {&title, &text, &formula, &source})
    {
        count += static_cast<int>(part->size());
        gaps += part->empty() ? 0 : 1;
    }
    return count * ui::HanFont::kLineHeight + (gaps - 1) * kGap;
}

ShowcasePages::Lines ShowcasePages::layOut(const Page &page, int width)
{
    using ui::HanFont::wrap;
    Lines lines;
    lines.title = wrap(page.title, width);
    lines.text = wrap(page.text, width);
    if (page.formula[0] != '\0')
        lines.formula = wrap(page.formula, width);
    lines.source = wrap(std::string("程式：") + page.source, width);
    return lines;
}

//************************************************************************
//
// * Where it goes in the window
//========================================================================
namespace
{
using ui::Rect;
constexpr int kStatus = 2; // lines kept for the live number or what is missing
} // namespace

Rect ShowcasePages::panel(int width, int height)
{
    const int wide = (std::max)(150, (std::min)(width * 11 / 25, 240));
    return {width - wide - 4, 4, wide, height - 8};
}

int ShowcasePages::choicesInRow(const Page &page, int width)
{
    int widest = 0;
    for (const Choice &choice : page.choices)
        widest = (std::max)(widest, ui::PixelFont::textWidth(choice.name) + 8);
    const int choices = static_cast<int>(page.choices.size());
    int across = (std::max)(1, choices);
    while (across > 1 && (width + 2) / across - 2 < widest)
        --across;
    // (4 and 1 look forgotten: 3 and 2)
    if (across < choices && choices <= 2 * across)
        across = (choices + 1) / 2;
    return across;
}

Rect ShowcasePages::textArea(const Rect &panel, const Page &page)
{
    const int width = panel.w - 2 * kPadding;
    const int choices = static_cast<int>(page.choices.size());
    const int across = choicesInRow(page, width);
    const int rows = 1 + (choices + across - 1) / across;
    return {panel.x + kPadding, panel.y + 18, width, panel.h - 18 - rows * kStep - 3};
}

int ShowcasePages::statusHeight(const Page &page)
{
    const bool says = page.live != Live::None || page.needs != Needs::Nothing;
    return says ? kGap + kStatus * ui::HanFont::kLineHeight : 0;
}

int ShowcasePages::dotFor(const Page &page, const Rect &panel, int scale)
{
    const Rect area = textArea(panel, page);
    const int status = statusHeight(page);
    int dot = (std::max)(1, scale - 1);
    for (; dot > 1; --dot)
    {
        const Lines lines = layOut(page, area.w * scale / dot);
        if (lines.height() + status <= area.h * scale / dot)
            break;
    }
    return dot;
}

// The contents: the keys under them, how many rows its longest column has
// (two chapters of six pages and the half row between them), and a page's.
const char *const ShowcasePages::kKeys[4] = {"← → 換頁", "↑ ↓ 或數字鍵 切換比較",
                                             "Enter 試玩，Esc 返回", "F1 隱藏面板，Home 目錄"};

std::string ShowcasePages::contentsLine(int page)
{
    return std::to_string(page + 1) + " " + all()[static_cast<size_t>(page)].title;
}

// As large as every line of it fits a column this many pixels wide.
int ShowcasePages::contentsDot(int pixels, int scale)
{
    int widest = 0;
    for (const char *text : kKeys)
        widest = (std::max)(widest, ui::HanFont::textWidth(text));
    for (int i = 0; i < static_cast<int>(all().size()); ++i)
        widest = (std::max)(widest, ui::HanFont::textWidth(contentsLine(i)));
    int dot = (std::max)(1, scale - 1);
    while (dot > 1 && (widest + 4) * dot > pixels)
        --dot;
    return dot;
}
