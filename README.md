# BonDriver_LinuxDVB

Linux 版 [EDCB][link_edcb] で使用可能な DVB デバイス用の BonDriver です。
[BonDriverProxy Linux][link_bdpl] に同梱されている BonDriver_DVB と比較して以下の特徴があります。

* Multi Delivery System
  * 単独チューナーで複数放送方式（ISDB-T/S/C, DVB-C/Annex A,C）を切り替えて使用可能なデバイスに対応
* TSMF (Transport Streams Multiplexing Frame)
  * [BonDriver_BDA][link_bda] 由来のコードにより、TSMF 形式に対応

## ビルド

ビルドには cmake と libdvbv5 が必要です。

```bash
# Ubuntu
sudo apt update
sudo apt install build-essential cmake libdvbv5-dev git
```

```bash
git clone https://github.com/hendecarows/BonDriver_LinuxDVB.git
cd BonDriver_LinuxDVB
git submodule update --init --recursive
mkdir build && cd build
cmake ..
make
```

## インストール

[EDCB][link_edcb] で使用する場合の、インストール方法は以下のとおりです。

* BonDriver_LinuxDVB.so と BonDriver_LinuxDVB.ini を、必要数コピーします
* BonDriver_LinuxDVB.ini 内の DvbAdapter と Space を修正します
  * DvbAdapter: `/dev/dvb/adapterN` のアダプター番号`N`をカンマ区切りで指定します (例: `DvbAdapter=0,1,2,3`)
  * Space: 利用するチャンネル空間を指定します (例: `Space=UHF,BS,CS110`)
* [EDCB][link_edcb] の BonDriver ディレクトリ `/usr/local/lib/edcb` にコピーします

### Max M4

[Max M4][link_maxm4] を ISDB-S で使用する場合は、TSID ではなく相対番号で指定します。詳細は、BonDriver_MaxM4.ini を確認してください。

* ISDB-T,S: adapter0, adapter1, adapter2, adpater3

```bash
cp BonDriver_LinuxDVB.so BonDriver_MaxM4.so
cp ../ini/BonDriver_MaxM4.ini .
sudo cp BonDriver_MaxM4.* /user/local/lib/edcb
```

```ini
; BonDriver_MaxM4.ini
DvbAdapter=0,1,2,3
Space=UHF,BS,CS110
```

### PT3

[PT3][link_pt3] の場合は、BonDriver_LinuxDVB.ini の DvbAdapter と Space を修正します。

* ISDB-S: adapter0, adapter1
* ISDB-T: adapter2, adpater3

```bash
for i in {S,T}; do cp BonDriver_LinuxDVB.so BonDriver_PT3-$i.so; done
for i in {S,T}; do cp ../ini/BonDriver_LinuxDVB.ini BonDriver_PT3-$i.ini; done
```

```ini
; BonDriver_PT3-S.ini
DvbAdapter=0,1
Space=BS,CS110

; BonDriver_PT3-T.ini
DvbAdapter=2,3
Space=UHF
```

```bash
sudo cp BonDriver_PT3-*.* /user/local/lib/edcb
```

## 謝辞

本プロジェクトは、以下のソフトウェアを基に作成されました。

* [BonDriver_LinuxPTX][link_ptx]
* [BonDriver_BDA][link_bda]
* [BonDriver_DVB][link_bdpl]
* [TMSF TLV対応パッチ][link_tlv]

## ライセンス

[MIT License][link_mit]

[link_edcb]: https://github.com/xtne6f/EDCB
[link_maxm4]: https://www.digital-devices.eu/shop/en/TV-Cards/All-TV-Cards/341/Digital-Devices-Max-M4-4x-Multi-Band-Tuner-TV-Card
[link_pt3]: https://earthsoft.jp/PT3/index.html
[link_bdpl]: https://github.com/u-n-k-n-o-w-n/BonDriverProxy_Linux
[link_ptx]: https://github.com/nns779/BonDriver_LinuxPTX
[link_bda]: https://github.com/radi-sh/BonDriver_BDA
[link_tlv]: https://pastebin.com/CHiz6GJj
[link_mit]: LICENSE
