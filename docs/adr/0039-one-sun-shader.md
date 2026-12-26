# ADR 0039：太陽光的 shader 只寫一份

狀態：採用
日期：2026-12-26

## 背景

Lighting 開時每個像素的光照有兩份手寫的 GLSL：OpenGL 的在 `AdvancedLighting.cpp`（GLSL 1.20），Vulkan 的是 `sun.frag`。海的 shader 從 ADR 0022 步驟 8a 起就由 `SeaGlsl::port()` 從 OpenGL 的產生，太陽光的還是照抄：五個共用標頭裡的函式有檢查確認抄得一字不差，但 `main()` 沒有，改一邊忘了另一邊只能等 `SunParityCheck` 的畫面差太多才發現。

逐行比對兩份（去掉註解、換掉名字）後，算式完全一樣，只差：Vulkan 專屬的光追陰影與間接光（ADR 0037）、鏤空貼圖與倒影的切法、以及陰影取樣點怎麼轉（OpenGL 查表 `kSpiral`，Vulkan 每一點自己算 cos、sin）。

## 決策

- 新的 `src/Render/Common/SunGlsl.*` 放唯一的一份，用 OpenGL 的名字寫。`openGlFragment()` 給 `AdvancedLighting`，`port()` 產生 `sun.frag`。
- **不用 `SeaGlsl::port()` 本身**：它自己排一個 uniform block，太陽的資料則是手排的 `Sun` block（`sunData.glsl`），C++ 的 `VulkanSun::SunData` 與光追的 shader 也讀它。所以 `SunGlsl` 用對照表把每個 uniform 換成那個 block 的欄位（`uLightDir` → `sun.lightDirection.xyz`），開關換成比較（`uHdr != 0` → `sun.scene.y > 0.5`）；換完還留著 OpenGL 的名字就算錯誤，`SeaParityCheck` 會說是哪一個。
- **只有一邊有的寫在 `#ifdef VULKAN` 裡**，和共用的放在一起；光追的函式整段放在 `kVulkanRays`，只貼進 Vulkan 的。
- `skyHorizon.glsl`、`materialOptics.glsl`（別的手寫 shader 也 `#include`）一起改由 `SunGlsl::shaderFiles()` 產生。
- 陰影取樣點的轉法**刻意各留各的**：兩種寫法只差浮點數最後幾位，但統一會動到其中一邊的畫面，這次重構不改畫面。

## 驗證

- Vulkan：`sun.frag` 的八種編法，新舊 SPIR-V 經 `spirv-opt` 最佳化後，把每個值換成「它是怎麼算出來的」再比（不看編號與讀 uniform 的先後），流程、取樣、輸出與每個算式全部相同。
- OpenGL：新舊原文經前處理、去掉註解後，只差兩個區域變數改名、兩個 uniform 宣告的位置與 `kSpiral` 那一行的寫法（同樣的運算）。
- 畫面：`SunParityCheck`、`SeaParityCheck`、`SceneryParityCheck`、`RayShadowCheck` 的 `--save` 在 llvmpipe 與 lavapipe 上新舊各跑一次，101 張圖逐位元組相同。

## 取捨

- 讀 `sun.frag` 時看到的是產生的檔案；要改得到 `SunGlsl.cpp`，再跑 `SeaParityCheck --write-shaders` 與 `check.ps1 -Stage shaders`，和海的 shader 一樣。
- vertex shader 仍是兩份：OpenGL 的從固定管線的矩陣與屬性還原，Vulkan 的讀打包好的頂點，沒有多少能共用的。
