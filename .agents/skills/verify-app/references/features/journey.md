# Light the Archipelago（點亮群島）

標題畫面的黃色按鈕，只有 Vulkan。程式：`JourneyPlay.*`（按鍵、鏡頭、畫面文字）、`JourneyGame.*`（規則）、`JourneyBuild.cpp`（鋪軌的操作與預覽）、`RailNetwork.*`（軌道網）、`RailRoute.*`（列車走的路）、`JourneySound.*`、`JourneyMap.*`（地圖交給規則的部分與自動玩家）、`JourneyWake.*`（醒了的地方）、`Archipelago.*`、`Realm.*`、`RealmShape.cpp`、`RealmRails.*`、`RealmLand.*`、`RealmSites.cpp`、`RealmFar.*`（地圖）。設計見 [ADR 0045](../../../../../docs/adr/0045-archipelago-in-pieces.md)。

## 自動

- `RailNetworkCheck`：鋪、接、岔路、環、拆、復原、存檔，和列車在網上開很遠，不需視窗。
- `JourneyCheck`：規則與地圖，不需視窗。印出舊鐵路多長、有沒有懸空或被擋，自動玩家騎完要幾秒、點亮幾盞，與亂走的人有沒有走死。
- `smoke -Only journey`：自動玩家玩到指定的秒數再拍。`--journey <秒>` 不能和 `--camera`、`--track`、`--time`、`--tour-at` 或 `--renderer opengl` 一起用。
- `--benchmark <檔> --journey 0`：自動玩時量幀數，用來找鋪軌、載入小塊時的停頓。

## 手動

玩之前先看 `data/expedition.txt` 是不是別人留下的進度，要重來就先搬開。

1. 標題畫面按 `Light the Archipelago`，或 `Play` 裡選同名的世界。停在 Glimmer Central 的月台，遠處有幾點閃爍的藍光與距離，上方提示按 `W`。
2. `W` 出發，不鋪任何軌道就能一路開：過海、過 The Sea Station（有人等著上車，列車自己停）、到 Tide Harbour 的岔路。全程沒有斷口，列車不會穿過方塊。
3. 移動滑鼠：綠色預覽從軌道盡頭朝看的方向轉。左鍵接上，右鍵復原上一步，滾輪改終點高度。看著大燈或 `?` 時預覽會對準它。
4. 岔路：前方出現箭頭，`A` 左、`D` 右，第一次會停下來等。看人有沒有面向列車、手腳有沒有穿過車身。
5. `F`：軌道自己一路往看的方向鋪，轉頭就轉彎。看著旁邊時，列車轉過去後鏡頭回到車後，不會一直轉圈。
6. 靠近有名字的地方：響一聲、出現橫幅與 `Place n of 38`，`?` 消失，周圍恢復顏色。Misty Springs、Red Mine Town、Tea Village、Foot of the Clouds 會多一節車與一個人。
7. 第一次到一個區域：橫幅是區域名。進站時畫面下方寫站名。
8. 大燈：光流過去，藍色條填滿後鏡頭拉遠，光圈擴散出去，巡航速度變快。最後一盞（多半是要自己鋪過去的 The Harbour Light）亮了之後整個世界醒過來。
9. `M`：走過的地方有顏色，其他是灰的；去過的區域才有名字、高低與 `?`；紅點是列車，黃線是軌道，白點是舊時代的車站。
10. 開過的地方回頭看仍有顏色。
11. `B` 鋪軌模式：鏡頭在軌道盡頭上方。左鍵選起點、鋪到準星；滾輪往外轉是抬高。預覽綠、黃、紅都看一次，紅的要有圈和原因。從軌道中段開一個岔路，接回自己後面成一個環，再指著舊軌道接上。右鍵拆掉選取的，`Ctrl+Z`、`Ctrl+Y` 來回。再按 `B` 回列車，開過每一個岔路。
    `R`：行進中按會停下、轉過去、再開。
12. Esc → `Quit to Title` 後再進來：軌道、列車位置、亮的地方都在，橫幅寫 `Welcome back`。`Start Again` 全部重來。
13. 回標題後開 `Play` 的 Grand Tour，軌道、鏡頭、時間、按鍵與列車的六節車都和平常一樣。
14. Renderer 選 OpenGL 重開：按鈕是灰的，寫 `(Vulkan only)`。

畫面大小 640×480（介面最小的情況）與 1920×1080 都看一次，說明文字不能超出畫面或蓋住準星。

## 假象

- 遠方的地輪廓方方的是簡化版（四級），靠近 260 單位才換成原本的方塊。不應該看到破洞、重疊閃爍或整塊消失。
- 第一次進這個世界要多等幾秒算遠處的地，之後讀 `data/saves/realm.world`。
- `--journey` 跳到後面再截圖時，頭幾幀附近的小塊還沒載入，會看到沒挖開的簡化版（鏡頭埋在樹葉或土裡）。加 `--frames 90` 再看。
- `--screenshot` 的時間是停住的，剛亮的放大效果只在那一瞬間看得到。
