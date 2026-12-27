# 軌道闖關（Coaster Canyon）

## 有什麼

- `Play` 的世界清單第三項 `Coaster Canyon` 打開關卡清單：六關各有三顆星，六關都過後 `Grand Opening` 可按。
- 進入後是 World 相機、`Edit` 開、看著這一段軌道。黃點是可以動的控制點，白箭頭是行駛方向，紅線是會撞岩石的地方。右上角的面板寫目標、提示、長度與標準、點數與上限，下面是 `Test (Enter)` 與 `Start over`。
- Enter、`P` 或快捷欄 `9` 發車，相機換成 Chase（或上次用的 Train）；下方顯示速度與 g 力。
- 失敗時車廂翻落，相機移到看得到的角度，面板寫原因與建議；`Fix it (Enter)` 回去改，`Again` 再看一次。過關時放彩紙，`Next (Enter)` 到下一關，`Improve` 回來改進。
- 回到編輯時，軌道上留著上次的速度顏色與失敗位置，直到改了軌道。
- 離開（`Quit to Title`、`Grand Tour`、`Cinematic`、載入軌道）會還原進來之前的軌道與設定。進度在 `data\trials.txt`。

## 怎麼用 CLI 驅動

- `smoke -Only trial-build`（第 1 關的草稿）、`trial-crash`（第 2 關撞牆後）、`trial-pass`（第 1 關過關）、`trial-ride-vulkan`（第 3 關行駛中）。
- 其他畫面：`--trial <1-6>[:solved] [--trial-at <秒>]`，時間停在那一刻。

## 容易騙過檢查的假象

- `--trial n:solved` 用的是內建解答，過關不代表編輯正常；編輯要自己拖一次點。
- 截圖與 `--trial n:solved` 不讀寫 `trials.txt`，所以星星一定從零開始，也不會蓋掉玩家的紀錄。

## 手動檢查

- 第 1 關：點一個黃點拖到岩柱旁邊，紅線消失後按 Enter，列車過得去；故意鋪出太高的坡，列車倒退並顯示 `TOO SLOW`。
- 車站的點選不到；`7` 加點到上限後再加會顯示原因；`8` 刪到剩兩點後不能再刪；`Ctrl+Z` 復原。行駛中按 `6` 打開 `Edit` 也不能改。
- 行駛中按 `T` 時間停住，列車與水晶都不動；再按一次繼續。
- 過關後關掉程式再開：星星與鋪好的軌道都在。
- 進闖關前改過軌道：`Quit to Title` 後選 `Flat Island`，原本的軌道還在。
