# niri-flick

Moonlight から Niri を操作するときに使える日本語フリックキーボード。
Linux x86-64 向けで、辞書と字形を内蔵した実行ファイル1つで動きます。

![日本語フリックキーボード](docs/keyboard.png)

## 使い方

PC の Niri セッションで実行します。

```sh
make
./niri-flick --collapsed
```

入力欄で自動表示されないときは右下の「あ」をタップ。
「変換」→「確定」で入力し、「Enter」で送信・改行します。

Sunshine と連動させる場合は、Do に `/path/to/niri-flick --start`、Undo に `/path/to/niri-flick --stop` を指定します。

[MIT License](LICENSE) · [辞書・字形のライセンス](NOTICES.txt)
