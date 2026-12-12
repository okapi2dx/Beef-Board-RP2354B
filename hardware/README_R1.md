# Beef Board RP2354B　R1 修正記録

2026-12-12　[f0afd98](https://github.com/okapi2dx/Beef-Board-RP2354B/tree/f0afd98846ca7fd546dd6b958fe84ef2ced0e8ee/hardware) を基準に、4極コネクタ15点を実装する仕様に合わせました。R1は基板の改版名です。

## 使用するファイル
[PCBWay用ZIP](PCBWay/Beef-Board-PCBWay-R1.zip)にGerber、穴加工、部品表、配置表、実装図、英文指示を収録しています。旧版との混用はできません。[KiCadプロジェクト](Beef-Board-RP2354B.kicad_pro)をKiCad 10で開いてください。[全77点の一覧](BOM_R1_77.csv)には不実装のJ60・J61も含みます。部品の手配には[実装用BOM](PCBWay/BOM_PCBWay_R1.csv)を使用してください。価格と在庫は未確認です。

## 変更内容（寸法はmm）
- J3はJST B2B-PH-K-S(LF)(SN)、J33・J34はB3B-PH-K-S(LF)(SN)。基板は元から2.00ピッチ、穴径0.70で適合。誤った低価格版を置き換えるBOMに統合。
- XH 24点はJST純正2.50ピッチに統一。J42・J43の穴径を0.95から0.90に統一。4極15点を実装。J60・J61のみ不実装。J2は穴径1.02。電源選択用2.54ショートピンは別手配。
- L60はAbracon AOTA-B201610S3R3-101-T。各パッド1.00×1.60、内側間隔1.00。中心を右へ0.26移し、+1V1ビアを0.50下へ移動。周辺配線も調整。左下原点の新中心はX51.506、Y25.612。
- Y1はLIMING 3225-12-10-10-10/4B。各1.20×1.10、中心間2.20×1.50。1・3信号、2・4接地。発振回路の直列抵抗は元の設計どおり未追加。試作で起動および発振を確認。
- J1・J4はGT-USB-7038A指定。信号列間1.65に調整。周辺D+配線の間隔を調整。挿入用端子のペースト開口を削除。旧7038Xの3Dモデルは外したためケース高さは実物で確認。
- 干渉していた8個の部品番号はF.Fabに移動。実装図で参照可能。

## 検査と残る確認
KiCad 10でゾーンを再充填。回路図の全端子接続、基板のパッド番号とネットは元版と一致。未配線・銅箔クリアランス・シルク・フットプリントライブラリ差異は0。実装位置75点、銅箔パッド中心323か所、穴・長穴138か所、ペースト中心197か所を照合。実機試験と製造先での確認は未実施。
- 配置余白の重なり7件は未解決。取付互換性を維持するため取付穴やコネクタは動かしていません。J16とJ43の公称本体間は0.888。取付穴中心からJST公称外形までの概算距離はH1/J31とH2/J32が6.048、H2/J8が6.216、H3/J43が6.016、H4/J10が5.434、H4/J41が6.403。最小はH4/J10で、外径11以上の同心円状の座金は公称外形にかかります。公差・ネジ頭・座金・相手側コネクタとケースの干渉を製造前に確認してください。
- 回路図との比較警告66件はUSBの複合端子表記とシールドの対応、未接続ピンの表記、取付穴4個。回路図から基板を再更新するときはUSBの端子割当を確認してください。ERCはU1 SWCLK駆動元なし1件、SWD関連の単独ラベル2件、シンボルライブラリ差14件。検査除外を追加していません。
- 寸法根拠はAbracon図面4ページ、LIMING図面7ページ、G-Switch、JST、XFCNの各図面です。

[Abracon](https://datasheet.lcsc.com/datasheet/pdf/0ca6a1bbc70fd13a89f7695ff7dd8558.pdf#page=4) / [LIMING](https://datasheet.lcsc.com/datasheet/pdf/fc1199c96e5c835e1143b018e930293b.pdf#page=7) / [USB](https://datasheet.lcsc.com/datasheet/pdf/7579eeb31e8c6c76b680a3bc95723412.pdf) / [XH](https://datasheet.lcsc.com/datasheet/pdf/51bbcb0476af7caf7f697437212da775.pdf) / [PH](https://datasheet.lcsc.com/datasheet/pdf/6324c8615b21464c92f0a46fe6f6545c.pdf) / [J2](https://datasheet.lcsc.com/datasheet/pdf/3b85a1cdf6ed945f2e278f00c1e42442.pdf)
