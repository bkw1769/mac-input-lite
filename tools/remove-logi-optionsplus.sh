#!/bin/bash
# Logi Options+ 를 깨끗하게 지웁니다. (Logi RightSight 웹캠 도구는 건드리지 않음)
# 사용법: sudo ./tools/remove-logi-optionsplus.sh
set -u
[ "$(id -u)" -eq 0 ] || { echo "관리자 권한이 필요합니다: sudo $0"; exit 1; }
USER_NAME="${SUDO_USER:-$(stat -f %Su /dev/console)}"
USER_HOME="$(dscl . -read "/Users/$USER_NAME" NFSHomeDirectory | awk '{print $2}')"
USER_ID="$(id -u "$USER_NAME")"

echo "▶ 실행 중인 Options+ 끄기"
launchctl bootout "gui/$USER_ID/com.logi.cp-dev-mgr" 2>/dev/null
launchctl bootout system/com.logi.optionsplus.updater 2>/dev/null
pkill -f logioptionsplus 2>/dev/null
pkill -f LogiPluginService 2>/dev/null
sleep 1

echo "▶ 시스템 파일 삭제"
for p in \
  /Library/LaunchAgents/com.logi.optionsplus.plist \
  /Library/LaunchDaemons/com.logi.optionsplus.updater.plist \
  "/Library/Application Support/Logitech.localized/LogiOptionsPlus" \
  /Applications/logioptionsplus.app \
  "/Applications/Utilities/Logi Options+ Driver Installer.bundle" \
  /Applications/Utilities/LogiPluginService.app
do
  [ -e "$p" ] && rm -rf "$p" && echo "  삭제: $p"
done
# RightSight 등 다른 Logitech 도구가 없으면 빈 상위 폴더도 정리
rmdir "/Library/Application Support/Logitech.localized" 2>/dev/null

echo "▶ 사용자 설정은 휴지통으로 이동"
for p in \
  "$USER_HOME/Library/Application Support/LogiOptionsPlus" \
  "$USER_HOME/Library/Application Support/Logi" \
  "$USER_HOME/Library/HTTPStorages/LogiPluginServiceNative" \
  "$USER_HOME/Library/Preferences/com.logi.cp-dev-mgr.plist" \
  "$USER_HOME/Library/Preferences/com.logi.optionsplus.plist" \
  "$USER_HOME/Library/Preferences/com.logi.optionsplus.driverhost.plist" \
  "$USER_HOME/Library/Preferences/com.logi.pluginservice.plist"
do
  [ -e "$p" ] && sudo -u "$USER_NAME" /usr/bin/trash "$p" && echo "  휴지통: $p"
done

echo "완료. 시스템 설정 > 로그인 항목 및 확장 프로그램 에 Logi 항목이 남아 있으면 끄세요."
