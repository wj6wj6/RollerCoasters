# ADR 0033：海底焦散改用池塘的光紋

日期：2026-12-12
狀態：採用

## 背景

海底的焦散原本是 `UnderwaterOptics.h` 的 `causticsRgb()` 從海面同一片浪算出來的：陽光穿過有斜率的水面後折射，落到海床時被擠在一起的地方變亮（折射映射的 1 / |det J|）。它在 #87、#121、caustic-bands 等 PR 調過很多次（網眼大小、光帶粗細、交會處的亮點、速度、色散），但在畫面上仍然像沙地上鋪了一張細線網。

使用者看了島上池塘的水底後表示：「海底的光紋能跟陸地上的水池長一樣就很不錯了」。池塘的光紋是水面 shader（`SeaGlsl` 的水面片段）畫的 `pondCaustic()`：一層細網，加上一層較寬、較慢的光帶，看起來是一片片柔和的亮帶。

## 決策

- `pondCaustic()` 從 `SeaGlsl.cpp` 的水面片段搬到 `UnderwaterOptics.h` 的 `kOceanWavesGlsl`（第二個字串常值；MSVC 單一常值上限 16380 bytes）。水面、海底光照、光柱與水下霧的 shader 都已經包含這段，池塘照舊用它。
- `causticsRgb()` 改成池塘的兩層光紋：
  - 取樣點與以前一樣，沿折射後的陽光往上找到水面的位置。光紋因此跟著太陽移動，影子裡照樣斷開。
  - 海的方塊是島的兩倍大，光紋也放大兩倍：細網 `s * 0.225`、寬帶 `s * 0.085`（池塘是 0.45、0.17），每格方塊看到的圖樣一樣；速度與池塘相同。
  - 兩層各扣掉自己的平均值（0.15、0.16），所以海床的平均亮度不變。細網權重 6、寬帶 3、整體 1.6 倍。用池塘的權重（3.5、2.5）時，經過場景光照只剩一點淡淡的痕跡。
  - 保留原本的一片片強弱變化、越深越淡、遠處淡出（`soften`），以及最低 0.3。
- 原本只給焦散用的 `oceanDetailSlopeChange()` 與 `kCausticPace` 一併刪除。海面的短波（`oceanDetailSlope()`）與光柱不受影響。
- Vulkan：`sun.frag` 照舊原樣帶著 `kOceanWavesGlsl` 與 `kUnderwaterOpticsGlsl`（`SeaParityCheck` 核對），海的 shader 用 `SeaParityCheck --write-shaders` 重產，`SpirV.h` 用 `-Stage shaders` 重產。

## 取捨

- 光紋不再由頭頂的浪算出，所以和海面的浪對不上。這一點本來就看不太出來：光紋只以三成的速度播放，而且水面與海床很少同時入鏡。
- 池塘的圖樣每隔幾格方塊會重複（細網約 28 單位、寬帶約 74 單位）。兩層的週期不同，再疊上原本的一片片強弱變化，所以看不出磁磚感。
- 每個像素少算很多：原本要對 20 道短波解析求導並往回追一步，現在是兩次 4 圈的 `pondCaustic()`。

## 回復

Revert 這個 PR 即可。舊的 `causticsRgb()` 與 `oceanDetailSlopeChange()` 會回來，`sun.frag` 與 `SpirV.h` 也一併還原。
