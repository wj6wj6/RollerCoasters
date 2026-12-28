# Light the Archipelago（點亮群島）

標題畫面的黃色按鈕，只有 Vulkan。程式：`JourneyPlay.*`（按鍵、鏡頭、畫面文字）、`JourneyGame.*`（規則）、`JourneyLine.*`（鋪軌）、`JourneySound.*`、`JourneyMap.*`（起點與自動玩家）、`Archipelago.*`、`LandCoarse.*`、`StormIsle.*`、`LandStorm.cpp`（地圖）。設計見 [ADR 0045](../../../../../docs/adr/0045-archipelago-in-pieces.md)。

## 自動

- `JourneyCheck`：規則與地圖，不需視窗。印出直直開過去的段數、時間與亮了幾盞海燈。
- `smoke -Only journey`：自動玩家玩到指定的秒數再拍。`--journey <秒>` 不能和 `--camera`、`--track`、`--time`、`--tour-at` 或 `--renderer opengl` 一起用。
- `--benchmark <檔> --journey 0`：自動玩整趟時量幀數，用來找鋪軌、載入小塊時的停頓。

## 手動

1. 標題畫面按 `Light the Archipelago`，或 `Play` 裡選同名的世界。等載入後站在南岸，遠方海上有一點閃爍的光，上方提示按 `W`。
2. `W` 出發，在軌道盡頭自己停下。提示改成按 `B`。
3. `B` 進入鋪軌：綠色預覽跟著準星走，左鍵接上，鏡頭跟到新的端點。右鍵拆最後一段，列車在上面時會說不行。滾輪或 `1`、`2` 換 `Rails`／`Hill`，接完一個 `Hill` 會自己換回 `Rails`。
4. 準星對著燈塔的塔身或自己的軌道：預覽變紅並說原因，左鍵不會接上。對著身後：變成轉彎，不是拒絕。
5. 靠近燈塔島時提示改用 `Hill`。把軌道接到塔下的車站，提示按 `B` 回列車。
6. 開過去：平地速度約 30，衝下 `Hill` 超過 45，光條變滿。列車周圍一圈有顏色，圈外是灰的。
7. 沿途七盞海燈：被照到就亮，亮後不熄。平地速度只照得到離軌道近的。
8. 靠近燈塔時光流過去，藍色條填滿後鏡頭拉遠看整座塔，光束轉動、顏色往外擴散、天亮、動物出現。之後出現結算卡，Enter 關掉，仍可繼續開車和鋪軌。
9. 開太慢時藍色條沒滿：提示按 `S` 倒車再來一次。已經有的光不會少。
10. Esc 選單：`Video Settings`、`Controls`、`Start Again`、`Quit to Title`。回標題後開 `Play` 的 Grand Tour，軌道、鏡頭、時間與按鍵都和平常一樣。
11. Renderer 選 OpenGL 重開：按鈕是灰的，寫 `(Vulkan only)`。

畫面大小 640×480（介面最小的情況）與 1920×1080 都看一次，說明文字不能超出畫面或蓋住準星。

## 假象

- 遠方的島輪廓方方的是簡化版，靠近 300 單位才換成原本的方塊。不應該看到破洞或整塊消失。
- `--screenshot` 的時間是停住的，海燈剛亮的放大效果只在那一瞬間看得到。
