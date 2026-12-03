# SIGN 에 코드 서명 인증서 이름/해시를 주면 그걸로 서명합니다. 기본값 "-" 는 ad-hoc 서명입니다.
# (ad-hoc 이면 다시 빌드할 때마다 macOS 권한을 다시 켜야 할 수 있습니다.)
SIGN ?= -
CC ?= clang
CFLAGS ?= -Os -Wall -Wextra

all: keyswap/keyswap gesturebtn/gesturebtn

keyswap/keyswap: keyswap/keyswap.c
	$(CC) $(CFLAGS) -framework CoreFoundation -framework IOKit -o $@ $<
	codesign -f -s "$(SIGN)" -i com.uptive.keyswap -o runtime $@

gesturebtn/gesturebtn: gesturebtn/gesturebtn.c gesturebtn/circlezip.m
	$(CC) $(CFLAGS) -framework CoreFoundation -framework IOKit -framework ApplicationServices -framework AppKit -framework UniformTypeIdentifiers -fobjc-arc -o $@ gesturebtn/gesturebtn.c gesturebtn/circlezip.m
	codesign -f -s "$(SIGN)" -i com.uptive.gesturebtn -o runtime $@

clean:
	rm -f keyswap/keyswap gesturebtn/gesturebtn

.PHONY: all clean
