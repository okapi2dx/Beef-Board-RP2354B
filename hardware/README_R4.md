# Beef Board RP2354B　R4 修正記録

[R3の最終設計](https://github.com/okapi2dx/Beef-Board-RP2354B/tree/615f582b3d42f4a71ee2e5072fbf77c7f018e4f4/hardware)から4点を追加しました。既存部品の位置と回転は共通です。既存端子の接続変更はJ40・J41の1番のみです。

## RGB端子

USB端子を上にして部品面から見たときの左からの並びです。AT90版のTT_LED・DAO_BARと同じ順です。

| R4の端子 | 1番 DATA | 2番 +5 V | 3番 GND |
|---|---|---|---|
| J40 ターンテーブル | GPIO1 → U4D → 5 V系 | VAUX_5V | GND |
| J41 センターバー | GPIO0 → U4C → 5 V系 | VAUX_5V | GND |

**R1は1番が電源、2番がDATAです。** R2〜R4ではこの2本が逆です。USBをすべて抜き、R1用に入れ替えたケーブルはAT90版の並びに戻してください。R4はJ41の下の「REV R4」と「D + G」で識別できます。

| 回路 | RP2354B側 | U4の信号ピン | LED側 |
|---|---|---|---|
| リング | U1.78、GPIO1、R64でプルダウン | 12 → 11 | TT_RGB_5V → J40.1 |
| バー | U1.77、GPIO0、R65でプルダウン | 9 → 8 | CENTER_RGB_5V → J41.1 |

- [U4](https://www.ti.com/lit/ds/symlink/sn74ahct125.pdf) はTI SN74AHCT125PWR、TSSOP-14。14番をVAUX_5V、7番をGNDに接続し、C12（100 nF）でバイパスします。全OEと未使用の入力2・5をGNDに固定し、出力3・6は開放です。R64・R65は各10 kΩで、起動時や補助給電のみのときに入力が浮くのを防ぎます。
- J2の1–2はJ1からUSB 1本で給電します。2–3はJ4からD1経由で給電します。負荷を増やす前に給電元とケーブルの許容電流を確認し、点灯中のU4の14番と7番の間が4.5〜5.5 Vに収まるか確認してください。特に補助給電時はD1の電圧降下に注意してください。
- [ファーム V1.03](../firmware/)で最初に低輝度の赤・緑・青を各出力で確認します。LED数と配線方向を確認し、先頭LEDのDINで信号波形・フレーム間隔を実測してください。J42・J43のUARTは従来どおりです。

## U3の入力
- [C1](https://www.lcsc.com/product-detail/C28234.html) はSamsung Electro-Mechanics CL21B225KOFNNNE（2.2 µF、16 V、X7R、±10%、0805）。[U3の標準回路図](https://datasheet.lcsc.com/datasheet/pdf/6334215d19505e864d16d9e12e383172.pdf#page=2)を参照し、VBUS_5VとGNDの間に実装します。
- C1のパッド1とU3のVIN、パッド2とU3のGNDを部品面で直結。入力のビアを移動し、GNDビアを追加しました。実装中心は左下原点でX42.596、Y42.762 mm、回転270°です。
- 試作時は5 V印加時の実効容量、USB接続時の突入電流、LED負荷変動時のVINと3.3 V出力波形を確認してください。

## 使用するファイル

[KiCadプロジェクト](Beef-Board-RP2354B.kicad_pro)をKiCad 10で開きます。両仕様とも50 SMT、30 THT、J60・J61不実装です。R3のGerberや配置表は流用できません。

- [JLCPCB用 Full-Coilank](JLCPCB/) は価格重視の実装仕様です。L60、FB1、C1、U3などが下記と異なります。
- [PCBWay用ZIP](PCBWay/Beef-Board-PCBWay-R4.zip)にGerber、穴加工、[実装用BOM](PCBWay/BOM_PCBWay_R4.csv)、配置表、実装図、英文指示を収録しています。[全82点の一覧](BOM_R4_82.csv)はこの仕様です。

## PCBWay実装部品（R3から継続）

JSTとAOTAを含むフットプリント名は既存の基板パターンを示します。発注にはBOMのメーカー型番を使います。[変更前のR3](https://github.com/okapi2dx/Beef-Board-RP2354B/tree/e3983934902f3b2b287b91b3043846d057e6d2f7/hardware)と実装表を混用しないでください。

|対象|メーカー型番|LCSC|個数|
|---|---|---|---:|
|L60|XR XRIM201612S3R3MBCA|[C39846627](https://www.lcsc.com/product-detail/C39846627.html)|1|
|J3|Ensheng Electronics ESWF-PH0XX-L-2X-C-B|[C55271988](https://www.lcsc.com/product-detail/C55271988.html)|1|
|J33,J34|Ensheng Electronics ESWF-PH0XX-L-3X-C-B|[C55271989](https://www.lcsc.com/product-detail/C55271989.html)|2|
|J5,J6,J7,J8,J40,J41|Ensheng Electronics ESWF-XH0XX-L-3X-C-B|[C55270976](https://www.lcsc.com/product-detail/C55270976.html)|6|
|J9,J10|Ensheng Electronics ESWF-XH0XX-L-2X-C-B|[C55271959](https://www.lcsc.com/product-detail/C55271959.html)|2|
|J11,J12,J13,J14,J15,J16,J17,J18,J19,J20,J21,J31,J32,J42,J43|Ensheng Electronics ESWF-XH0XX-L-4X-C-B|[C55271960](https://www.lcsc.com/product-detail/C55271960.html)|15|
|J22|Ensheng Electronics ESWF-XH0XX-L-5X-C-B|[C55271961](https://www.lcsc.com/product-detail/C55271961.html)|1|

- PHはピッチ2.00 mm、穴径0.70 mm。XHはピッチ2.50 mm、穴径0.90 mm。試作時に相手側の嵌合と保持、ピン順、J3の負荷電流と発熱を確認してください。
- L60の各パッドは1.00 × 1.60 mm、内側間隔は1.00 mmです。[XR推奨図](https://datasheet.lcsc.com/datasheet/pdf/cc77a01f19fe606ab3da4a035cdf93b1.pdf)の間隔0.50 mmとは異なります。製造前に端子とパッドの重なりを確認してください。巻線方向の表示がなく、基板の点から[Raspberry Piの指定方向](https://datasheets.raspberrypi.com/rp2350/hardware-design-with-rp2350.pdf#page=8)を確認できません。量産前に接合状態、起動、1.1 Vのリップル、負荷変動時の電圧と温度を評価してください。
- J60・J61のみ不実装。J2の2.54 mmショートピンは別手配。

## その他の実装仕様（寸法はmm）
- Y1はLIMING 3225-12-10-10-10/4B。各1.20×1.10、中心間2.20×1.50。1・3信号、2・4接地。発振回路の直列抵抗は元の設計どおり未追加。試作で起動および発振を確認。
- J1・J4はGT-USB-7038A指定。信号列間1.65に調整。周辺D+配線の間隔を調整。挿入用端子のペースト開口を削除。旧7038Xの3Dモデルは外したためケース高さは実物で確認。
- 干渉していた8個の部品番号はF.Fabに移動。実装図で参照可能。

## 検査と残る確認
KiCad 10.0.6でゾーンを再充填し、[DRC](DRC.json)と[ERC](ERC.json)を実行しました。R3から新たな指摘はなく、未配線は0件です。実機試験は未実施です。

- 配置余白の重なり7件は未解決。取付互換性を維持するため取付穴やコネクタは動かしていません。J16とJ43は同じ向きで列間6.638 mm、ESWF公称奥行5.80 mmから算出した隙間は0.838 mmです。取付穴中心から旧JST公称外形までの概算距離はH1/J31とH2/J32が6.048、H2/J8が6.216、H3/J43が6.016、H4/J10が5.434、H4/J41が6.403。最小はH4/J10で、外径11以上の同心円状の座金は公称外形にかかります。公差・ネジ頭・座金・相手側コネクタとケースの干渉を製造前に確認してください。
- 回路図との比較警告66件はUSBの複合端子表記とシールドの対応、未接続ピンの表記、取付穴4個。回路図から基板を再更新するときはUSBの端子割当を確認してください。ERCはU1 SWCLK駆動元なし1件、SWD関連の単独ラベル2件、シンボルライブラリ差14件。検査除外を追加していません。
- 下記のAbracon図面は旧ランドの参照用です。

[Abracon](https://datasheet.lcsc.com/datasheet/pdf/0ca6a1bbc70fd13a89f7695ff7dd8558.pdf#page=4) / [LIMING](https://datasheet.lcsc.com/datasheet/pdf/fc1199c96e5c835e1143b018e930293b.pdf#page=7) / [USB](https://datasheet.lcsc.com/datasheet/pdf/7579eeb31e8c6c76b680a3bc95723412.pdf) / [XH](https://datasheet.lcsc.com/datasheet/pdf/d62ce978ac34791b38df0a3e8ef8035f.pdf) / [PH](https://datasheet.lcsc.com/datasheet/pdf/40c9547be95d1e6baa983ff1c13c7504.pdf) / [J2](https://datasheet.lcsc.com/datasheet/pdf/3b85a1cdf6ed945f2e278f00c1e42442.pdf)
