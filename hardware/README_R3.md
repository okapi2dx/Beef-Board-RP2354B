# Beef Board RP2354B　R3 修正記録

[R2の設計データ](https://github.com/okapi2dx/Beef-Board-RP2354B/tree/6312352227ebb02a60bac891bb509ab05b06c06f/hardware)に、U3の入力コンデンサC1を1点追加しました。表面実装46点、挿入実装30点、合計76点を実装します。部品位置、RGBのピン順、ファームウェアはR2と共通です。今回の部品変更ではR3の銅箔・穴加工・マスク・印刷を維持しています。

## U3の入力
- [C1](https://www.lcsc.com/product-detail/C28234.html) はSamsung Electro-Mechanics CL21B225KOFNNNE（2.2 µF、16 V、X7R、±10%、0805）。[U3の標準回路図](https://datasheet.lcsc.com/datasheet/pdf/6334215d19505e864d16d9e12e383172.pdf#page=2)を参照し、VBUS_5VとGNDの間に実装します。
- C1のパッド1とU3のVIN、パッド2とU3のGNDを部品面で直結。入力のビアを移動し、GNDビアを追加しました。実装中心は左下原点でX42.596、Y42.762 mm、回転270°です。
- 試作時は5 V印加時の実効容量、USB接続時の突入電流、LED負荷変動時のVINと3.3 V出力波形を確認してください。

## RGB端子
USB端子を上にして部品面から見ると、J40とJ41の端子は左から1・2・3番です。1番は角の丸い四角形のパッドです。

| R3の端子 | 1番 DATA | 2番 +5 V | 3番 GND |
|---|---|---|---|
| J40 ターンテーブル | GPIO1（3.3 V） | VAUX_5V | GND |
| J41 センターバー | GPIO0（3.3 V） | VAUX_5V | GND |

**R1とR2・R3で1番と2番が逆です。** R3にはJ41の下に「REV R3」と「D + G」の印字があります。R1は1番が+5 V、2番がDATA、3番がGNDです。R1用に1番と2番を入れ替えたケーブルは、R3で使う前にAT90版の並びに戻してください。USBをすべて抜いてから配線を確認してください。

R3はAT90版のTT_LED・DAO_BARと同じピン順です。DATAはRP2354Bからの3.3 V出力です。接続するLEDの入力電圧仕様を確認してください。

## 使用するファイル
[PCBWay用ZIP](PCBWay/Beef-Board-PCBWay-R3.zip)にGerber、穴加工、部品表、配置表、実装図、英文指示を収録しています。旧版との混用はできません。[KiCadプロジェクト](Beef-Board-RP2354B.kicad_pro)をKiCad 10で開いてください。[全78点の一覧](BOM_R3_78.csv)には不実装のJ60・J61も含みます。部品の手配には[実装用BOM](PCBWay/BOM_PCBWay_R3.csv)を使用してください。価格と在庫は未確認です。

## R3 実装部品の変更（試作評価用）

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
KiCad 10.0.6でゾーンを再充填し、[DRC](DRC.json)と[ERC](ERC.json)を実行しました。R2から追加した接続はC1の2端子です。未配線は0件で、DRC・ERCの指摘はR2と同じです。実機試験は未実施です。R2のGerberや穴加工データを混用しないでください。

- 配置余白の重なり7件は未解決。取付互換性を維持するため取付穴やコネクタは動かしていません。J16とJ43は同じ向きで列間6.638 mm、ESWF公称奥行5.80 mmから算出した隙間は0.838 mmです。取付穴中心から旧JST公称外形までの概算距離はH1/J31とH2/J32が6.048、H2/J8が6.216、H3/J43が6.016、H4/J10が5.434、H4/J41が6.403。最小はH4/J10で、外径11以上の同心円状の座金は公称外形にかかります。公差・ネジ頭・座金・相手側コネクタとケースの干渉を製造前に確認してください。
- 回路図との比較警告66件はUSBの複合端子表記とシールドの対応、未接続ピンの表記、取付穴4個。回路図から基板を再更新するときはUSBの端子割当を確認してください。ERCはU1 SWCLK駆動元なし1件、SWD関連の単独ラベル2件、シンボルライブラリ差14件。検査除外を追加していません。
- 下記のAbracon図面は旧ランドの参照用です。

[Abracon](https://datasheet.lcsc.com/datasheet/pdf/0ca6a1bbc70fd13a89f7695ff7dd8558.pdf#page=4) / [LIMING](https://datasheet.lcsc.com/datasheet/pdf/fc1199c96e5c835e1143b018e930293b.pdf#page=7) / [USB](https://datasheet.lcsc.com/datasheet/pdf/7579eeb31e8c6c76b680a3bc95723412.pdf) / [XH](https://datasheet.lcsc.com/datasheet/pdf/d62ce978ac34791b38df0a3e8ef8035f.pdf) / [PH](https://datasheet.lcsc.com/datasheet/pdf/40c9547be95d1e6baa983ff1c13c7504.pdf) / [J2](https://datasheet.lcsc.com/datasheet/pdf/3b85a1cdf6ed945f2e278f00c1e42442.pdf)
