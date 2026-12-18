# ソフトウェア実験Ⅱ・Ⅲ：マルチタスクカーネル

MC68VZ328（68000 互換）ボードで動くマルチタスクカーネルを C 言語で作る、5 人の班のリポジトリ。

**いまの段階: テーマ3 個人開発部**（12/18 から 1/7 の試問まで）。共同開発部は完成（タグ `theme3-common`）、テーマ2 も完成（タグ `theme2-final`）。

**目次**
1. [テーマ3 個人開発部：アプリの作り方](#テーマ3-個人開発部アプリの作り方) ← いまここ
2. [使い方（clone・make）](#使い方clonemake)
3. [日程とテーマ](#日程とテーマ)
4. [テーマ3 共同開発部（完成）](#テーマ3-共同開発部完成)
5. [テーマ2：マルチタスクカーネル（完成）](#テーマ2マルチタスクカーネル完成)
6. [テーマ1（個人・完成）](#テーマ1個人完成)
7. [git の決まり](#git-の決まり)・[配布ファイル](#配布ファイルdist)・[ビルドの仕組み](#ビルドの仕組み)

テキストのページ番号は `C-jikken_SW2_3_20241210.pdf` の印刷ページ。

---

## テーマ3 個人開発部：アプリの作り方

1 人 1 つのマルチタスクアプリを、一番上の `user_<名前>.c` に作る（例: `user_kamii.c`）。共同では作らない。決まりの根拠は[共同開発部の I1〜I12](#最初に決めること)。

### 手順

1. 自分のブランチを切る（I12）。

   ```sh
   cd ~/mtk && git switch main && git pull
   git switch -c user-<名前>
   ```

2. ひな形をコピーする。

   ```sh
   cp user_template.c user_<名前>.c     # ひな形から始める
   ```

3. ビルドする。`user_` で始まる .c を置くだけで `make user_<名前>` ができる。`Makefile` を直す必要はない。

   ```sh
   make user_<名前>                      # → user_<名前>.abs
   ```

4. 実機で動かす。ポート 1 も使うときは、端末を 2 つ開く（`m68k-termUSB0` と `m68k-termUSB1`）。1 台のボードの COM1 と COM2 の両方をつなぐ（I1）。

   ```sh
   m68k-term                             # xm user_<名前>.abs
   ```

5. 動いたら commit と push をして、main へ PR を出す（I12）。

### 決まり（12/18 決定）

| 項目 | 決まり | 根拠 |
|---|---|---|
| タスク | `NUMTASK`（8）まで。足りないときは #3 に言う | I10 |
| スタック | 1 タスク `STKSIZE` = 4096 バイト。`fprintf` を使うタスクで測った最大は 756 バイト | I10 |
| セマフォ | `NUMSEMAPHORE`（8）のうち 2〜7 番を自由に使ってよい（初期値 0）。0 = `SEM_COM0_OUT`・1 = `SEM_COM1_OUT`（初期値 1）。ひな形の `main` は `init_sem_count()` を呼ぶので、初期値はそろっている | I9 |
| 出力の排他 | 複数のタスクから同じポートへ `printf`・`fprintf` するときは、`P(SEM_COM0_OUT)`〜`V(SEM_COM0_OUT)`（ポート 1 なら `SEM_COM1_OUT`）で囲む | I9 |
| `main` | `main`・`exit`・タスクは自分の `user_<名前>.c` に書く。`main` は `init_com_streams()` → `init_kernel()` → `init_sem_count()` → `set_task()` × n → `begin_sch()` の順（ひな形のとおり） | I9・I11 |
| ストリーム | ポート 0 は `printf`・`scanf`（または `com0out`・`com0in`）、ポート 1 は `fprintf(com1out, …)`・`fscanf(com1in, …)`。使う .c に `extern FILE *com1out;` などを書く | I7・I8 |
| ブランチ | 作業は `user-<名前>` ブランチで行い、`user_<名前>.c` だけを直す。main へは PR で入れる | I12 |
| 共有のファイル | `mtk_c.*`・`mtk_asm.s`・`csys68k.c`・`inchrw.s`・`outchr.s`・`Makefile*` は直さない。直したいときは別のブランチで PR を出し、班に一声かける | I12 |

### 使える部品

部品（カーネル・`csys68k.c`・`inbyte`/`outbyte`）は `test3` と同じ。違うのは最後の 1 つ（`test3.c` の代わりに `user_<名前>.c`）だけ。

| 部品 | 中身 | 宣言 |
|---|---|---|
| `P(n)`・`V(n)` | セマフォ | `mtk_c.h` |
| `inkey(ch)` | ポート `ch` に入力があれば 0x00〜0xff、なければ −1。待たずにすぐ返る（I3） | 使う .c に `extern int inkey(int ch);` |
| `show_ready()`・`show_sem(n)`・`show_all_queues()` | キューの表示。`set_dbg_out(com1out)` でポート 1 に出せる。`fshow_*(fp)` は出力先を選べる | `mtk_c.h` |
| `fill_stacks()`・`fshow_stack_usage(fp)` | スタックの使用量を測る（使い方は `test/test3_dbg.c`） | `mtk_c.h` |

- ファイルを分けたい、ほかの .c も一緒にリンクしたいときは #4 に言う。
- 共同開発部の部品（`inkey`・`com1out`・排他の決まり）で困ったら、[分担](#分担共同開発部ファイルごと)の担当に聞く。

---

## 使い方（clone・make）

**このリポジトリの一番上がそのまま `mtk` フォルダ**。実験室の PC では `~/mtk` に clone する。

```sh
git clone https://github.com/KamiiAoto/softexp2-os.git ~/mtk   # 初回だけ
cd ~/mtk && git pull                                            # 作業の前に必ず
make test2                                                      # test2.abs ができる
m68k-term                                                       # C-\ c → xm test2.abs → c → 何かキー
```

- 準備のコマンドは要らない。`make test1`〜`test3` が必要なものを自動で用意する（[ビルドの仕組み](#ビルドの仕組み)）。
- `make` は実験室の PC でしか動かない。

<details>
<summary>初めて clone するとき：<code>~/mtk</code> にテーマ1 のファイルが残っている場合</summary>

`~/mtk` があると clone できない。先に名前を変えて退避する。

```sh
mv ~/mtk ~/mtk.theme1
```

退避したファイルは、clone した後に自分の `theme1/<名前>/` へコピーしてコミットしておく（[テーマ1](#テーマ1個人完成)）。

</details>

### make の使い方

`~/mtk` で実行する。できた `<名前>.abs` を `m68k-term` で `xm <名前>.abs` して動かす。

| コマンド | ソース | 中身 |
|---|---|---|
| `make test3` | `test3.c` | テーマ3 共同開発部の結合試験（第3章の例 1・2） |
| `make test3_i1` | `test/test3_i1.c` | I1：2 ポート目に出入りできるか（モニタを直接呼ぶので、今の main でも試せる） |
| `make test3_ch` | `test/test3_ch.c` | モニタの ch の番号と実機のポートの対応を調べる（ch = 0〜3 で送受信） |
| `make test3_fd` | `test/test3_fd.c` | fd とポートの対応（`write`/`read`/`fcntl`/`fprintf(com1out)`）。12/16 実機確認済み |
| `make test3_ex3` | `test3_ex3.c` | 第3章の例 3：ポート 1 への出力をセマフォで排他する（#5） |
| `make test3_dbg` | `test/test3_dbg.c` | #3 の追加分：`init_sem_count`・表示関数の出力先（ポート 1）・キューの整合チェック・スタック使用量 |
| `make user_<名前>` | `user_<名前>.c` | 個人開発部のアプリ（[アプリの作り方](#テーマ3-個人開発部アプリの作り方)） |
| `make test2` | `test2.c` | テーマ2 の基本の試験（タスク 2 つが交互に文字を出す） |
| `make test2_d1`〜`test2_d5c` | `test/test2_dN.c` | テーマ2 の段階ごとの試験（[D1〜D5](#段階ごとの試験d1d5)） |
| `make test1` | `test1.c` | テーマ1。`theme1/<名前>/` の中で実行する |
| `make clean` | | 生成物（`.o`・`.abs`・`.hex` など）を消す |

- `test2` と `test2_d*` は同じ部品（`crt0.s`・`csys68k.c`・`inchrw.s`・`outchr.s`・`mtk_asm.s`・`mtk_c.c`）を使い、最後の 1 つ（`test2.c` か `test/test2_dN.c`）だけが違う。`.abs` はどちらも一番上にできる。
- 各試験で何を見ればよいか（期待する出力）は、[D1〜D5 の表](#段階ごとの試験d1d5) と各ファイルの先頭のコメント。
- 試験を増やすときは、`test/test2_xxx.c` を作り、`Makefile` の `TEST2_STAGES` に名前を足す。

### フォルダ構成

```
~/mtk/
├── mtk_c.h, mtk_c.c, mtk_asm.s           カーネル（班で 1 つ。テーマ2 で作った）
├── crt0.s, csys68k.c, inchrw.s, outchr.s  C ライブラリとの接続（テーマ3 で直す）
├── test2.c, test/test2_d1.c 〜 d5c.c      テーマ2 の試験
├── test3.c, test/test3_i1.c               テーマ3 の試験
├── user_<名前>.c                          個人のアプリ（12/18 から）
├── docs/テーマ2_動作記録.md                テーマ2 の実機の結果（レポート・試問用）
├── docs/テーマ3_インタフェース.md          テーマ3 の担当のあいだで決めたこと（I1〜I12 の詳細）
├── Makefile, Makefile.1〜3                ビルド設定
├── theme1/<名前>/                         テーマ1（個人）
└── dist/                                  配布ファイル（中身は変えない）
```

- テーマ2 以降はリファレンスモニタ `mon_r2_230k+sc5v2.o` を使う。`make` が自動で `mon.o` にするので、**一番上には `mon.s` を置かない**。
- 一番上の `inchrw.s`・`outchr.s` は、テーマ1 の安森版を入れたもの。

---

## 日程とテーマ

| 日付 | 内容 |
|---|---|
| 11/27(金) | テーマ1 終了・テーマ2 開始（分担決定） |
| 12/10(木) | テーマ2 終了・テーマ3 開始 |
| **12/16(水)** | **テーマ1 レポート締切・試問** |
| 12/18(金) | テーマ3 個人開発部の開始 |
| 12/22(火) | テーマ2,3 試問の告示 |
| **1/7(木)** | **テーマ2,3 レポート締切・試問**（1–6 班 1/7、7–12 班 1/8） |

| テーマ | 内容 | 作業 | 置き場所 | 状態 |
|---|---|---|---|---|
| テーマ1 | C ライブラリの移植（`inbyte`/`outbyte`） | 個人 | `theme1/<名前>/` | 完成 |
| テーマ2 | マルチタスクカーネル | 班で分担 | 一番上 | 完成（`theme2-final`） |
| テーマ3 共同開発部 | fd 対応・`fcntl` | 班で分担 | 一番上 | 完成（12/18、タグ `theme3-common`） |
| テーマ3 個人開発部 | マルチタスクアプリ | 個人 | `user_<名前>.c` | 12/18 から |

提出（p.3–4）: カーネルは班で 1 つ、user タスクは個人ごと。誰のファイルか分かるように、ファイル名に名前を入れる。

---

## テーマ3 共同開発部（完成）

12/18 に完成（タグ `theme3-common`）。決めたことは下の「最初に決めること」、細かい中身と実機の結果は [`docs/テーマ3_インタフェース.md`](docs/テーマ3_インタフェース.md)。

テーマ3 は 2 つに分かれる（`12 テーマ3着手以降の目標.txt`）。

| 部分 | 中身 | 作業 | 置き場所 |
|---|---|---|---|
| 共同開発部 | fd 対応・`fcntl`・ストリームの割当て | 班で分担 | 一番上 |
| 個人開発部 | マルチタスクアプリ（1 人 1 つ。共同では作らない） | 個人 | `user_<名前>.c` |

- UART2 を使えるようにする作業は不要になった（リファレンスモニタ `mon_r2` が 2 ポート対応済み）。
- 共同開発部は量が少ないので、**最初にインタフェースを決めて 12/17 ごろまでに終え、個人アプリに時間を回す**。

### 分担（共同開発部・ファイルごと）

テーマ2 と同じく、全員がどれか 1 つの開発責任者になる。ファイルごとに持ち主を 1 人にして、git で衝突しないようにする。

| # | 担当範囲 | ファイル | 言語 | 担当 |
|---|---|---|---|---|
| 1 | **1 文字の入出力**：`inbyte(port)`・`outbyte(port, c)` をポート番号つきにする、`inkey(port)`（オプション、p.15）。入力待ちの間 CPU を握り続けない工夫も検討 | `inchrw.s`, `outchr.s` | asm | 安森 |
| 2 | **C ライブラリ**：`read`/`write` で fd をポートに対応させる（EBADF、エコーは読んだポートへ）、`fcntl`、ストリームを割り当てる関数と `com0in`・`com0out`・`com1in`・`com1out` | `csys68k.c` | C | 副田 |
| 3 | **カーネルの設定と表示**：`NUMTASK`・`NUMSEMAPHORE`・`STKSIZE` の見直し（スタックが足りるかの確認）、セマフォ番号の割り振り表、キューを表示する関数の出力先を選べるようにする | `mtk_c.h`, `mtk_c.c`（表示関数） | C | 松岡 |
| 4 | **結合試験とビルド**：`test3.c`（第3章の例 1・2）、`Makefile.3`（各自のアプリのビルド）、2 ポートの実機確認と 2 端末の手順、テーマ2 の再確認（`test2_d*`） | `test3.c`, `Makefile.3` | C・make | 神井 |
| 5 | **排他**：複数のタスクが同じポートへ出力するときの決まり（ポートごとのセマフォ）、第3章の例 3 | `test3.c`（例 3） | C | 田邉 |

- カーネル本体（`mtk_c.c` の表示関数以外・`mtk_asm.s`）は基本的に変えない。変えるときは班に一声かける。
- `inbyte`/`outbyte` の形を変えると `test2` も新しい形でビルドされる。統合したら `test2_d*` をもう一度通して、テーマ2 の動作を再現できることを確かめる（試問で再現が要る）。
- 共同開発部ができたら、全員が個人開発部に移る。アプリで共同開発部の物（`inkey`・`com1out`・排他の決まり）を使うときは、その担当に聞く。

### 最初に決めること

担当のあいだで合わせること。決まったら「決めたこと」の欄を埋める。

| # | 合わせること | 関係する担当 | 決めたこと |
|---|---|---|---|
| I1 | GETSTRING/PUTSTRING に `D1 = 1` を渡すと UART2 に出入りできるか（実機で確かめる） | 4（全員の前提） | 解決（12/16）。1 台のボードの COM1・COM2 の両方につなげば出入りできる。配布モニタの PUTSTRING/GETSTRING は ch = 1 で 2 文字以上を一度に扱うと誤るので、1 文字ずつ呼ぶ（[docs](docs/テーマ3_インタフェース.md)） |
| I2 | **`inbyte`/`outbyte` の引数の順と型**（asm 側の引数の位置が変わる）。決めたら勝手に変えない | 1 ↔ 2 | **12/11 決定：案 A（ポートが先）**。`char inbyte(int ch)`・`void outbyte(int ch, unsigned char c)`。asm の位置・古い呼び方の直し方は [`docs/テーマ3_インタフェース.md`](docs/テーマ3_インタフェース.md) |
| I3 | `inkey` を作るか。作るなら引数と戻り値（入力があれば 0x00〜0xff、なければ −1） | 1 ↔ 全員 | **12/11 決定：作る**。`int inkey(int ch)`。入力があれば 0x00〜0xff、なければ −1（1 回だけ見てすぐ返る） |
| I4 | 対応しない fd のときの返し方（資料は「EBADF にする」とだけ） | 2 | **実装済み**。`errno = EBADF` にして `-1` を返す（`read`・`write` とも）。`test3_fd` の `e` で確認（12/16） |
| I5 | `read` のエコーを読んだポートへ返すこと、BS キーの扱い | 2 | **実装済み**。エコー・改行（`\r\n`）・BS の消去は、読んだポートへ返す。BS は `0x7f` で 1 文字消す（`\x08 \x08` を出す）。`0x08` は BS として扱わない |
| I6 | `fcntl` の置き場所（`csys68k.c` に足すか、新しいファイルにして `Makefile.3` を直すか） | 2 ↔ 4 | **`csys68k.c` に足した**（`Makefile.3` は直さない）。`F_GETFL` なら `O_RDWR`、ほかは 0。`stdarg.h` を使い、`...` を省略しない |
| I7 | ストリーム変数を定義する .c と extern を書くヘッダ、割当て関数の名前、`main` のどこで呼ぶか | 2 ↔ 4・全員 | **実装済み**。変数は `csys68k.c` で定義する。割当て関数は `int init_com_streams(void)`（成功で 0、失敗で −1）。`main` の最初（stdio を使う前）で呼ぶ。**12/18 決定：ヘッダは作らない**。使う .c に `extern FILE *com1out;` などを書く（`user_template.c`・`test3_ex3.c` と同じ） |
| I8 | ポート1 は fd 4 だけ使うか。ポート0 側で fd 3 を使う場面があるか | 2 ↔ 全員 | **実装済み**。ポート 1 は fd 4 だけ。fd 3 は `com0in`・`com0out` が使う（ポート 0 の入出力）。`stdin`/`stdout` は今までどおり fd 0・1 |
| I9 | 出力の排他の決まり（ポートごとのセマフォ番号、`fprintf` を P/V で囲む）、共同開発部用とアプリ用のセマフォ番号の割り振り | 5 ↔ 3 | **12/18 決定**。`mtk_c.h` の割り振り表（#3）を正とする：0 = `SEM_COM0_OUT`・1 = `SEM_COM1_OUT`（初期値 1）、2〜7 = アプリで自由に使う（初期値 0）。アプリは `init_kernel()` の後に `init_sem_count()` を呼ぶ。複数のタスクが同じポートへ `printf`・`fprintf` するときは `P(SEM_COMn_OUT)`〜`V(SEM_COMn_OUT)` で囲む。共同開発部の試験（`test3_ex3` など）は自分で count を入れているので、直さない |
| I10 | `NUMTASK`・`STKSIZE` を増やすか（アプリのタスク数、`fprintf` のスタック使用量） | 3 ↔ 全員 | **12/18 決定**。`STKSIZE` = 4096 のまま（`test3_dbg` で測った最大は 756 バイト）。`NUMTASK` は個人アプリで 7 タスク使う人がいるので 5 → 8 にした（12/18）。さらに足りないときは #3 に言う |
| I11 | 各自のアプリのビルド方法（`main` をどこに書くか、`make` の呼び方）。`test3.c` は共同開発部の試験に使う | 4 ↔ 全員 | **決定（12/17、PR #2 を merge）**。`main` は各自の `user_<名前>.c` に書き、`make user_<名前>` で作る（上の「個人開発部：アプリの作り方」） |
| I12 | ブランチの切り方。`theme2-final` を壊さない。共同開発部ができたらタグ（例: `theme3-common`） | 4 ↔ 全員 | **12/18 決定**。共同開発部はタグ `theme3-common`。個人開発部は各自 `user-<名前>` ブランチで `user_<名前>.c` だけを直し、main へは PR で入れる。共有のファイル（`mtk_c.*`・`mtk_asm.s`・`csys68k.c`・`inchrw.s`・`outchr.s`・`Makefile*`）を直したいときは、別のブランチで PR を出し、班に一声かける |

### 進め方

| いつ | やること |
|---|---|
| 12/10(木) | 分担と I1〜I12 を決める。できれば I1（2 ポート目の実機確認と 2 端末の起動）も |
| 〜12/15 ごろ | 各自の担当を書いて単体で試す |
| 12/16(水) | テーマ1 レポート締切・試問 |
| 〜12/17 ごろ | 読み合わせ → 統合 → `test3`（例 1〜3）→ `test2_d*` の再確認 → タグ |
| 12/18(金) | 個人開発部の開始（各自の `user_<名前>.c`） |
| 1/7(木) | テーマ2,3 レポート締切・試問 |

12/11〜12/15 のどの日が実験日かは予定表に書かれていないので確認する。

### 仕様（テキスト第3章 p.50–53）

| 項目 | 決まり |
|---|---|
| `read` の fd | 0, 3 → ポート0、4 → ポート1、ほかは EBADF |
| `write` の fd | 1, 2, 3 → ポート0、4 → ポート1、ほかは EBADF |
| 対応付けの場所 | `read`/`write` の中（`inbyte`/`outbyte` はエラーを返す作りでないため） |
| `fcntl(fd, cmd, ...)` | `F_GETFL` なら `O_RDWR`、ほかは 0。`#include <stdarg.h>`（テキストの `varargs.h` は誤り）。`...` は省略しない |
| ストリーム | `fdopen` で `com0in`・`com0out`・`com1in`・`com1out` を作る関数を、`main` の早い段階で呼ぶ |
| 使い方 | `scanf`/`printf` は今までどおりポート0。ポートを選ぶときは `fscanf`/`fprintf` |
| 2 ポート目 | USB-シリアルアダプタ経由。`m68k-termUSB0` と `m68k-termUSB1` を 2 つの端末で起動する |

---

## テーマ2：マルチタスクカーネル（完成）

D1〜D5 とオプション 2.5.6 まで実機で確認済み（タグ `theme2-final`）。実機の結果は [`docs/テーマ2_動作記録.md`](docs/テーマ2_動作記録.md)。

### ゴール

複数の C の関数（**ユーザタスク**）を、切り替えながら同時に動かす**カーネル**を作る（テキスト 2.1 p.20）。タスクが切り替わるきっかけは 2 つ。

1. **タイマ割込み**: 一定時間たったら次のタスクへ（時分割）
2. **セマフォの P**: 資源が取れなかったタスクは休眠し、V で起こされるまで待つ

### しくみ

| 層 | 中身 |
|---|---|
| ユーザ（`test2.c`） | `main()`: `init_kernel` → `set_task` × n → `begin_sch`。タスク `task1()`, `task2()`, … は `P()` / `V()` を呼ぶ |
| カーネル：タスク管理 | TCB、ready キュー、タスクごとのスタック |
| カーネル：タイマ | `hard_clock`: 割込みのたびに今のタスクを ready の末尾へ戻し、次のタスクへ `swtch` |
| カーネル：セマフォ | `pv_handler` → `p_body` / `v_body` → `sleep` / `wakeup` → `swtch` |
| モニタ（配布の `mon.o`） | `trap #0` の入出力（GETSTRING / PUTSTRING）とタイマ設定（SET_TIMER） |

- **TCB**（タスクごとの管理表）に、中断したときのスタックの位置（SSP）を覚えておく
- **ready キュー**に、実行を待っているタスクが並ぶ。セマフォごとにも待ちキューがある
- タスクを切り替えるとき（`swtch`）は、今のタスクのレジスタを全部スタックに積み、次のタスクのスタックから全部戻す

### 分担と関数

**機能ごとに分けた**（テキスト図 2.6、`08 3日目の目標.txt`）。

| # | 機能 | 関数・仕事 | 言語 | テキスト | 担当 |
|---|---|---|---|---|---|
| 1 | データ構造・キュー・デバッグ表示 | `mtk_c.h`（型・定数・大域変数）、`addq`/`removeq`（キューの末尾に入れる／先頭から取り出す）、`sched`、`sleep`/`wakeup`、キューを表示する関数 | C | p.32–38 | 松岡 |
| 2 | タスクの登録と開始 | `init_kernel`、`set_task`、`init_stack`（スタックを「中断した形」に作る）、`begin_sch`、`test2.c` の `main` | C | p.35–37 | 副田 |
| 3 | タスクの切替え | `first_task`、`swtch`（今のタスクを保存して `next_task` を再開） | asm | p.38–41 | 安森 |
| 4 | タイマ・最終テスト | `init_timer`、`hard_clock`、`skipmt`、カーネル内のタイマ割込みの扱い、2.5.7 のテスト（D5） | asm・C | p.41–48 | 神井 |
| 5 | セマフォ | `P`/`V`（`trap #1`、P = 0 番、V = 1 番）、`pv_handler`（asm）、`p_body`/`v_body`（C） | asm・C | p.37–40 | 田邉 |

<details>
<summary>機能のあいだで合わせたこと</summary>

| 合わせること | 関係する機能 |
|---|---|
| TCB のフィールドの並び ⇔ asm 側の `TCB_SIZE`・`TCB_STACK_PTR` | 1 ↔ 3 |
| `init_stack` が積む順番 ⇔ `first_task`・`swtch` が戻す順番（図 2.8 p.37） | 2 ↔ 3 |
| `addq`・`removeq` の引数と、空のキューで返す値 | 1 ↔ 2, 4, 5 |
| `sleep`・`wakeup` の引数（セマフォ ID）、`swtch` を呼ぶ前に `next_task` を決めておくこと | 1 ↔ 3, 5 |
| `swtch` が積む SR、`hard_clock` の戻り方（RTS）と退避するレジスタ | 3 ↔ 4 |
| `p_body`・`v_body` の引数の渡し方（スタックに 4 バイト） | 5 |

</details>

### 段階ごとの試験（D1〜D5）

試問では動作の再現を求められる（4日目txt）。テキスト p.42 の D1〜D5 を、`test2.c` とは別のファイルで `test/` に残してある。

```sh
make test2_d3 && m68k-term     # xm test2_d3.abs
```

| make | 段階 | 確かめること | 期待 |
|---|---|---|---|
| `test2_d1` | D1 | タイマ OFF で最初のタスクが動く（`init_stack` ⇔ `first_task`） | `task1: n` が出続け、`task2` は出ない |
| `test2_d2` | D2 | タイマ ON でも最初のタスクが動き続ける（`init_timer`） | `task1: n` が 10 秒以上続く、`ready=[ ]` |
| `test2_d3` | D3 | タイマで 2 巡目以降も切り替わる（`swtch`・`hard_clock`・キュー） | A → B → C → A … が約 1 秒ごと、`curr=1 ready=[ 2 3 ]` |
| `test2_d4` | D4 | セマフォ表示タスクを動かしながら P/V | `in`/`out` が同じタスクで対になる、待ちが `queue` に並ぶ |
| `test2_d5a` | D5 | 図 2.9 バイナリセマフォ主導（表 2.1） | A → B → C の順 |
| `test2_d5b` | D5 | 図 2.10 Step 2 カウンティングセマフォ主導（表 2.2、`skipmt`） | A → B → C の順、`count=-2` |
| `test2_d5c` | D5 | 図 2.11 タスクの同期（表 2.3、`skipmt`） | 1・2・3 がそろうたびに `sync`（順は不同） |

- D1 は、`task1` の先頭でモニタの RESET_TIMER を呼んでタイマを止めている（カーネルの `begin_sch` は `init_timer` を呼ぶため）。
- D2 はタスク 1 つで試す（`hard_clock` が同じタスクに戻す）。デバッグ中は `hard_clock` を RTS だけにして試した。
- D5 の表 2.1〜2.3 と照らした実機の出力（2026-12-09）は、試験のときだけ記録用のコードを足して取った。ここの試験には入れていない。

---

## テーマ1（個人・完成）

自分のフォルダを作って、そこで作業する。他人のフォルダは編集しない。

<details>
<summary>手順と作るファイル</summary>

```sh
cd ~/mtk && git pull
mkdir -p theme1/<名前> && cd theme1/<名前>
tar xzf ../../dist/mtk-hina.tgz --strip-components=1   # 配布のひな形を展開
cp ../kamii/Makefile .                                 # 自動準備つきの Makefile

# テーマ1 を ~/mtk で進めていた人（退避した ~/mtk.theme1 から持ってくる）
cp ~/mtk.theme1/{mon.s,inchrw.s,outchr.s,test1.c} .
# これから始める人
cp <ソフトウェア実験Ⅰの simple_os.s> mon.s             # 簡易 OS を mon.s にする

make test1
git add . && git commit -m "テーマ1（<名前>）" && git push   # 生成物は .gitignore で除かれる
```

| 作る・直すファイル | やること | テキスト |
|---|---|---|
| `mon.s` | `.global monitor_begin` / `.extern start` / `jmp start` を追加。`jmp start` の前で割込みを有効にする | 1.3.2 |
| `inchrw.s` | `inbyte`：GETSTRING で 1 文字読む。失敗したらリトライ | 1.4.1 |
| `outchr.s` | `outbyte`：PUTSTRING で 1 文字書く。失敗したらリトライ | 1.4.2 |
| `test1.c` | `main()` の**無限ループの中**にテストを書く | 1.4.3 |

注意: `mon.s` の作業領域は使わない。レジスタは壊すものだけ退避する（`%D0` は戻り値）。

</details>

---

## git の決まり

- 作業の前に `git pull`
- 自分のフォルダ・担当のファイル以外は編集しない（`mtk_c.h` など共有のものを変えるときは班に一声かける）
- 生成物（`.o`, `.abs`, `.map` など）はコミットしない（`.gitignore` 済み）
- 動いたらタグを付けておく（例: `theme1-<名前>`、`theme2-final`、`theme3-common`）

## 配布ファイル（`dist/`）

| ファイル | 中身 | 配布日 |
|---|---|---|
| `mtk-hina.tgz` | 作業フォルダのひな形 | 11/24 |
| `mon_r2_230k+sc5v2.tgz` | リファレンスモニタと readme（2024/12/14 版） | 11/24 |
| `Howto_Replace_mon.txt` | モニタの差し替え手順（Shift_JIS） | 11/24 |
| `csys68k_changeBSkey_v2.c` | BS キーのコードをマクロにした `csys68k.c` | 11/24 |
| `test1_escseq.c` | xterm のエスケープシーケンスのサンプル（EUC-JP） | 11/24 |
| `soft-jikken.tgz` | 修正版のビルド設定（gcc 11・`python3` 用の `make.conf`） | 11/27 |
| `Makefile.moodle` | `LIB_JIKKEN=~/.local/lib/soft-jikken` にした `Makefile` | 11/27 |
| `soft-jikken_instructions.txt` | 上の 2 つの使い方（Moodle では `instructions.txt`） | 11/27 |

Shift_JIS・EUC-JP のファイルは `iconv -f SHIFT_JIS -t UTF-8 ファイル名` のようにして読む。

## ビルドの仕組み

`make test1`〜`test3` は、足りないものを自動で用意してからビルドする。

| 足りないもの | 自動でやること | 書いてある場所 |
|---|---|---|
| `~/.local/lib/soft-jikken/make.conf` | `dist/soft-jikken.tgz` を `~` に展開（初回だけ） | `Makefile` |
| `mon.o` | `dist/mon_r2_230k+sc5v2.tgz` から取り出す | `Makefile.1`〜`.3`（一番上だけ） |
| `mon.glis` | 空のファイルを作る | 〃 |

`make clean` で `mon.o` などが消えても、次の `make` でまた用意される。

<details>
<summary>なぜ必要か（詳しく）</summary>

- **`soft-jikken.tgz`**: 実験室の `/usr/local/lib/soft-jikken/make.conf` は gcc 5 の場所（`-L/usr/local/lib/gcc/m68k-elf/5`）を見ているが、実験室の gcc は 11 で、`5/` には `libgcc.a` がない。そのままだとリンクで `cannot find -lgcc` になる（2026-11-27 確認）。また `.LIS` を作る `gal.py` が Python 2 用のまま。Moodle の `soft-jikken.tgz` はこの 2 点を直した版（元の版は中の `make_org.conf`）。
- **`mon.o`**: `.o` は git に入らないので、clone したばかりのフォルダにはない。
- **`mon.glis`**: `testN.LIS` を作るのに `mon.glis`（`mon.s` をアセンブルするとできるリスティング）が要る。`mon.s` を置かないのでできず、`make` が止まってしまう。空のファイルでも `gal3.py` は問題なく読む。
- `Makefile` は Moodle 版をもとに、`LIB_JIKKEN ?= $(HOME)/.local/lib/soft-jikken` にし、子の make に `$(MAKEFLAGS)` を渡す行を消した。なので `make test2 LIB_JIKKEN=...` で別の場所も指せる。

</details>

## 関連

- ソフトウェア実験Ⅰ（アセンブラの簡易 OS `simple_os.s`）: [`softexp-os`](https://github.com/KamiiAoto/softexp-os) の `sw1/`
