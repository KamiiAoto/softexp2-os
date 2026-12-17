################################################################
### makefile for C Jikken.
### Yoshinari Nomura <nom@csce.kyushu-u.ac.jp>
### $Id: Makefile,v 1.1.1.1 2001/04/08 06:29:47 nom Exp $
################################################################

LIB_JIKKEN ?= $(HOME)/.local/lib/soft-jikken

default:
	@echo '###################################################'
	@echo '# make test1  -- build test1.abs                  #'
	@echo '# make test2  -- build test2.abs                  #'
	@echo '# make test2_d1 ... test2_d5c -- D1〜D5 の試験     #'
	@echo '# make test3  -- build test3.abs                  #'
	@echo '# make test3_i1 -- I1 2 ポート目の確認             #'
	@echo '# make test3_ch -- モニタの ch とポートの対応        #'
	@echo '# make test3_fd -- fd とポートの対応（統合版の確認）  #'
	@echo '# make test3_ex3 -- 例 3（ポート 1 への出力の排他）  #'
	@echo '# make test3_dbg -- #3 の表示関数・スタック使用量    #'
	@echo '# make user_<名前> -- 個人のアプリ user_<名前>.c      #'
	@echo '# make clean  -- cleanup current directory        #'
	@echo '# make depend -- make dependency in .depend       #'
	@echo '###################################################'

TEST2_STAGES = test2_d1 test2_d2 test2_d3 test2_d4 test2_d5a test2_d5b test2_d5c
TEST3_STAGES = test3_i1 test3_ch test3_fd test3_ex3 test3_dbg

# 個人開発部のアプリ。一番上の user_<名前>.c ごとに make user_<名前> ができる。
USER_APPS = $(basename $(wildcard user_*.c))

.PHONY: test1 test2 test3 $(TEST2_STAGES) $(TEST3_STAGES) $(USER_APPS)

all: test1 test2 test3

test1:
	$(MAKE) LIB_JIKKEN=$(LIB_JIKKEN) -f Makefile.1
test2:
	$(MAKE) LIB_JIKKEN=$(LIB_JIKKEN) -f Makefile.2
test3:
	$(MAKE) LIB_JIKKEN=$(LIB_JIKKEN) -f Makefile.3

# テーマ2 の段階ごとの試験（テキスト p.42 の D1〜D5）。部品は test2 と同じで、test2.c の代わりに test/test2_dN.c を使う。
$(TEST2_STAGES):
	$(MAKE) LIB_JIKKEN=$(LIB_JIKKEN) -f Makefile.2 PROGRAM=$@

# テーマ3 の試験。部品は test3 と同じで、test3.c の代わりに test3_xxx.c を使う（一番上になければ test/ から探す）。
$(TEST3_STAGES):
	$(MAKE) LIB_JIKKEN=$(LIB_JIKKEN) -f Makefile.3 PROGRAM=$@

# 個人のアプリ。部品は test3 と同じで、test3.c の代わりに user_<名前>.c を使う。
$(USER_APPS):
	$(MAKE) LIB_JIKKEN=$(LIB_JIKKEN) -f Makefile.3 PROGRAM=$@

include $(LIB_JIKKEN)/make.conf

# make.conf がなければ，修正版の soft-jikken.tgz を ~ に展開する（初回だけ）。
# 実験室の /usr/local/lib/soft-jikken は gcc 5 用のままで -lgcc が見つからないため。
$(LIB_JIKKEN)/make.conf:
	tar xzf dist/soft-jikken.tgz -C $(HOME)
