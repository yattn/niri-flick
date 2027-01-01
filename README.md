# niri-flick

Moonlight から Niri を操作するための日本語フリックキーボード。
Linux x86-64 向けの単一バイナリです。漢字変換には PC 側の Fcitx5 と Mozc を使います。

![日本語フリックキーボード](docs/keyboard.png)

## 使い方

Fcitx5 で「キーボード」「Mozc」の順に登録し、Mozc は標準のローマ字入力に設定します。
Niri セッションで実行してください。

```sh
make
./niri-flick --check
./niri-flick --collapsed
```

入力欄で自動表示されないときは右下の「あ」をタップ。
「変換」→「確定」で入力し、「Enter」で送信・改行します。
Fcitx5 と連携できない場合は手動入力のみです。パスワード入力には使わないでください。

Sunshine と連動させる場合は、Do に `/path/to/niri-flick --start`、Undo に `/path/to/niri-flick --stop` を指定します。

[MIT License](LICENSE) · [字形のライセンス](NOTICES.txt)
