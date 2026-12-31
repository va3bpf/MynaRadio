# Languages

One file is one language, for the radio's screens and for the programming software (CPS). English (`en.json`) and Chinese
(`zh.json`) are ours. Any other language is welcome from whoever speaks it.

一个文件就是一种语言，电台界面和写频软件（CPS）共用。我们只维护英文和中文，其他语言欢迎大家翻译。

## Use one that somebody made

1. Put the files (`xx.json`) into one folder.
2. In the CPS open **Languages and fonts** and press **Choose folder…**. Every language in it appears, with how much of it is translated.
3. Connect the radio, tick the languages, press **Write languages and fonts**. The fonts a language needs are ticked with it.
4. Choose the language in the radio's Display menu, or in the CPS under Settings. The CPS itself speaks the language chosen at its top right.

## Make one

1. Copy `en.json` to the code of your language: `de.json`, `fr.json`, `pt-BR.json`.
2. Change `code` (the same as the file's name), `name` (in its own letters, 23 bytes at most) and `english_name` (15 bytes at most).
3. Translate the values, not the keys. `strings` is what the radio says, `cps` what the CPS says. You may do only one of the
   two, or a part: delete what you leave out, and it is shown in English.
4. Choose your folder in the CPS. **n left out** beside the language lists what cannot be used, and why.
5. Write it to the radio and look at every screen: does the text fit?
6. Send us the file, and tell us which screens you looked at.

Rules:

| | |
|---|---|
| Length | A text of the radio has at most 39 bytes in UTF-8: a letter with an accent or a Cyrillic one counts 2, a Chinese character 3. The screen usually has less room than that; keep to about the length of the English. |
| `%d`, `%s`, `%u` … | A text of the radio must have the same ones as the English, in the same order. |
| `{0}`, `{1}` … | A text of the CPS must have the same ones; their order may change. |
| Letters | The radio's fonts have Latin with all accents, Vietnamese, Greek, Cyrillic, and Chinese (GB2312) with kana. Other scripts need a font first: please ask. |

## 翻译方法

1. 把 `en.json` 复制成你的语言代码，例如 `de.json`，改 `code`、`name`、`english_name`。
2. 只翻译冒号右边的文字。`strings` 是电台上的，`cps` 是写频软件里的。可以只翻译一部分：没有翻译的删掉，会显示英文。
3. 电台的每条文字最多 39 字节（UTF-8），`%d`、`%s` 等要和英文一样，顺序也一样；`{0}`、`{1}` 不能少，顺序可以变。
4. 在 CPS 的“语言和字库”页点“选择文件夹…”，选文件所在的文件夹。旁边的“n 条不能用”会说明哪里有问题。
5. 写进电台，每个画面都看一遍，然后把文件发给我们。

After a text in the firmware (`src/ui/text.h`) or in `en.json` was changed: `python tools/res.py texts` checks all files here,
lists what they lack, and brings `en.json` and the CPS up to date.
