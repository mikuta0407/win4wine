#!/bin/bash
set -euo pipefail
root=$(cd -- "$(dirname -- "$0")/.." && pwd)
# Another output directory and MINGW_CC/MINGW_WINDRES build the probes for
# x86_64 too, e.g. to check the patches from 64-bit applications.
out=${WIN4WINE_PROBES:-$root/.local/bridge}
mkdir -p "$out"
compile() {
    local target=$1 temporary
    shift
    temporary=$(mktemp "$target.XXXXXX")
    if "${MINGW_CC:-i686-w64-mingw32-gcc}" -std=c11 -Wall -Wextra -Werror -O2 \
        "$@" -o "$temporary"; then
        chmod 755 "$temporary"
        mv -f -- "$temporary" "$target"
    else
        rm -f -- "$temporary"
        return 1
    fi
}
# The reference probe can stay open while a new version is built.
# Publish a new inode instead of truncating a PE mapped by Wine.
for name in shellhook title-change wine-restore exit-windows shell-activation shell-layout-sync wine-maximize workarea no-redraw button-size system-menu rebar print-window foreign-icons mono-advance text-vcenter taskbar-fonts nc-context-menu marlett-caption frame-control default-position ui-state screen-capture text-mask; do
    compile "$out/$name-test.exe" -municode "$root/tests/$name.c" -luser32 -lgdi32
done
compile "$out/size-move-snap-test.exe" "$root/tests/size-move-snap.c" -luser32
compile "$out/glass-partial-paint-test.exe" "$root/tests/glass-partial-paint.c" -lgdi32 -luser32
compile "$out/file-acl-test.exe" -municode "$root/tests/file-acl.c" -ladvapi32
compile "$out/accounts-test.exe" -municode "$root/tests/accounts.c" -ladvapi32 -lnetapi32
compile "$out/accounts-provider-test.exe" -municode "$root/tests/accounts-provider.c" -ladvapi32 -lnetapi32
compile "$out/computer-name-test.exe" -municode "$root/tests/computer-name.c" -lnetapi32
compile "$out/toolbar-layout-test.exe" -municode "$root/tests/toolbar-layout.c" -luser32 -lgdi32
compile "$out/stretch-map-test.exe" -municode "$root/tests/stretch-map.c" -lgdi32 -lmsimg32
compile "$out/stretch-centres-test.exe" "$root/tests/stretch-centres.c" -lgdi32
compile "$out/size-grip-test.exe" "$root/tests/size-grip.c" -luser32 -lgdi32
compile "$out/setupapi-delreg-test.exe" "$root/tests/setupapi-delreg.c" -lsetupapi -luser32 -ladvapi32
compile "$out/stock-fonts-dpi-test.exe" "$root/tests/stock-fonts-dpi.c" -lgdi32 -luser32
compile "$out/caption-button-widths-test.exe" "$root/tests/caption-button-widths.c" -luxtheme -lgdi32 -luser32 -ladvapi32 \
    -Wl,--major-subsystem-version,6,--minor-subsystem-version,1
compile "$out/tool-window-caption-test.exe" "$root/tests/tool-window-caption.c" -luxtheme -lgdi32 -luser32 \
    -Wl,--major-subsystem-version,4,--minor-subsystem-version,0
compile "$out/frame-hit-test-test.exe" "$root/tests/frame-hit-test.c" -luxtheme -lgdi32 -luser32 \
    -Wl,--major-subsystem-version,4,--minor-subsystem-version,0
compile "$out/frame-metrics4-test.exe" "$root/tests/frame-metrics.c" -luxtheme -luser32 -lgdi32 \
    -Wl,--major-subsystem-version,4,--minor-subsystem-version,0
compile "$out/frame-metrics6-test.exe" "$root/tests/frame-metrics.c" -luxtheme -luser32 -lgdi32 \
    -Wl,--major-subsystem-version,6,--minor-subsystem-version,1
compile "$out/title-bar-info-test.exe" "$root/tests/title-bar-info.c" -luxtheme -luser32 \
    -Wl,--major-subsystem-version,6,--minor-subsystem-version,1
compile "$out/margin-shrink-test.exe" -municode "$root/tests/margin-shrink.c" -luxtheme -lgdi32 -luser32
compile "$out/part-shrink-test.exe" "$root/tests/part-shrink.c" -luxtheme -lgdi32 -luser32
compile "$out/theme-part-clip-test.exe" "$root/tests/theme-part-clip.c" -luxtheme -lgdi32 -luser32
compile "$out/cached-queries-test.exe" "$root/tests/cached-queries.c" -luser32 -lgdi32
compile "$out/remembered-answers-test.exe" "$root/tests/remembered-answers.c" -luser32 -ladvapi32
compile "$out/many-apartments-test.exe" "$root/tests/many-apartments.c" -lole32 -luuid
compile "$out/hkcu-software-test.exe" "$root/tests/hkcu-software.c" -ladvapi32
compile "$out/task-manager-test.exe" "$root/tests/task-manager.c" -luser32
compile "$out/task-manager-windows-test.exe" "$root/tests/task-manager-windows.c" -luser32
compile "$out/button-base-class-test.exe" "$root/tests/button-base-class.c" -luser32
compile "$out/list-view-classes-test.exe" "$root/tests/list-view-classes.c" -lcomdlg32 -luser32
compile "$out/console-link-test.exe" "$root/tests/console-link.c" -lole32 -luuid -lshell32 -lgdi32 -luser32
compile "$out/nc-preview-test.exe" "$root/tests/nc-preview.c" -lgdi32 -luser32
compile "$out/text-wrap-test.exe" -municode "$root/tests/text-wrap.c" -lgdi32 -luser32
compile "$out/text-underline-test.exe" -municode "$root/tests/text-underline.c" -lgdi32 -luser32
compile "$out/foreground-focus-test.exe" -mwindows "$root/tests/foreground-focus.c" -luser32
compile "$out/alt-tab-test.exe" -municode "$root/tests/alt-tab.c" -luser32
compile "$out/midi-synth-test.exe" "$root/tests/midi-synth.c" -lwinmm
compile "$out/alpha-blend-test.exe" -municode "$root/tests/alpha-blend.c" -lgdi32
compile "$out/part-black-test.exe" -municode "$root/tests/part-black.c" -luxtheme -lgdi32 -luser32
compile "$out/notify-icon-test.exe" "$root/tests/notify-icon.c" -luxtheme -lshell32 -lgdi32 -luser32
compile "$out/notification-balloon-test.exe" "$root/tests/notification-balloon.c" -lshell32 -luser32
compile "$out/theme-threads-test.exe" "$root/tests/theme-threads.c" -luxtheme -lgdi32 -luser32
compile "$out/menu-layout-test.exe" -municode "$root/tests/menu-layout.c" -luser32 -lgdi32
compile "$out/menu-separator-test.exe" -municode "$root/tests/menu-separator.c" -luser32
compile "$out/menu-height-test.exe" "$root/tests/menu-height.c" -lgdi32 -luser32
compile "$out/menu-theme-layout-test.exe" -municode -mwindows "$root/tests/menu-theme-layout.c" -lgdi32 -luser32
compile "$out/status-height-test.exe" -municode -mwindows "$root/tests/status-height.c" -lcomctl32 -lgdi32 -luser32
compile "$out/tab-focus-test.exe" -municode -mwindows "$root/tests/tab-focus.c" -lcomctl32 -lgdi32 -luser32
compile "$out/trackbar-size-test.exe" -municode -mwindows "$root/tests/trackbar-size.c" -lcomctl32 -lgdi32 -luser32
compile "$out/listview-layout-test.exe" -municode -mwindows "$root/tests/listview-layout.c" -lcomctl32 -luxtheme -lgdi32 -luser32
compile "$out/msgbox-layout-test.exe" -municode -mwindows "$root/tests/msgbox-layout.c" -luser32
compile "$out/theme-part-sizes-test.exe" -municode "$root/tests/theme-part-sizes.c" -luxtheme -lgdi32 -luser32
compile "$out/rebar-bands-test.exe" -municode "$root/tests/rebar-bands.c" -luser32
compile "$out/number-format-test.exe" -municode "$root/tests/number-format.c"
compile "$out/jet-test.exe" -municode "$root/tests/jet.c" -lole32 -loleaut32 -luuid
compile "$out/notify-broadcast-test.exe" -municode "$root/tests/notify-broadcast.c" -luser32
compile "$out/dm-reposition-test.exe" -municode "$root/tests/dm-reposition.c" -luser32
compile "$out/screen-saver-test.exe" "$root/tests/screen-saver.c" -luser32 -ladvapi32
compile "$out/stat-lx-probe-test.exe" -municode "$root/tests/stat-lx-probe.c"
compile "$out/shell-item-images-test.exe" -municode "$root/tests/shell-item-images.c" -lshell32 -lole32 -luuid -lgdi32
compile "$out/thumbnail-surrogate-test.exe" -municode "$root/tests/thumbnail-surrogate.c" -lshell32 -lole32 -luuid -lgdi32 -luser32
compile "$out/theme-documentation-test.exe" -municode "$root/tests/theme-documentation.c" -luxtheme
compile "$out/listview-positions-test.exe" "$root/tests/listview-positions.c" -lcomctl32
compile "$out/nc-activate-flash-test.exe" "$root/tests/nc-activate-flash.c" -luser32
compile "$out/os-edition-test.exe" "$root/tests/os-edition.c"
compile "$out/caption-ncactivate-test.exe" "$root/tests/caption-ncactivate.c" -lgdi32 -luser32
compile "$out/cleartype-test.exe" -municode "$root/tests/cleartype.c" -luser32 -lgdi32 -ladvapi32
compile "$out/icon-alpha-test.exe" -municode "$root/tests/icon-alpha.c" -luser32 -lgdi32
compile "$out/gl-perf-test.exe" "$root/tests/gl-perf.c" -lopengl32 -lgdi32 -luser32
compile "$out/clip-exit-test.exe" "$root/tests/clip-exit.c" -luser32 -lgdi32
compile "$out/shreg-set-path-test.exe" "$root/tests/shreg-set-path.c" -lshlwapi -ladvapi32
compile "$out/msi-descriptor-test.exe" -municode "$root/tests/msi-descriptor.c" -ladvapi32
compile "$out/surrogate-test.exe" "$root/tests/surrogate.c" -lole32 -luuid -ladvapi32
# Its manifest names no architecture, so it serves the 64-bit build too.
"${MINGW_WINDRES:-i686-w64-mingw32-windres}" -I "$root/tests" \
    "$root/tests/windows-folder-comctl32.rc" "$out/windows-folder-comctl32-res.o"
compile "$out/windows-folder-comctl32-test.exe" -municode \
    "$root/tests/windows-folder-comctl32.c" "$out/windows-folder-comctl32-res.o" -lcomctl32 -luser32
compile "$out/sheet-button-pressed-test.exe" "$root/tests/sheet-button-pressed.c" \
    "$out/windows-folder-comctl32-res.o" -lcomctl32 -luser32
compile "$out/list-add-items-test.exe" "$root/tests/list-add-items.c" \
    "$out/windows-folder-comctl32-res.o" -lcomctl32 -lgdi32 -luser32
compile "$out/preview-temp-test.exe" -municode "$root/tests/preview-temp.c" -luser32 -lgdi32
compile "$out/open-folders-test.exe" "$root/tests/open-folders.c" -lshell32 -lole32
compile "$out/shown-file-system-test.exe" -municode "$root/tests/shown-file-system.c"
compile "$out/ncm-frames-test.exe" -municode "$root/tests/ncm-frames.c" -luser32
compile "$out/desktop-listview-test.exe" "$root/tests/desktop-listview.c" -luser32
compile "$out/foreign-child-test.exe" "$root/tests/foreign-child.c" -lgdi32 -luser32
compile "$out/scheme-cursors-test.exe" "$root/tests/scheme-cursors.c" -ladvapi32 -lgdi32 -luser32
compile "$out/expand-paths-test.exe" "$root/tests/expand-paths.c" -lshell32 -luser32

compile "$out/hung-window-test.exe" -municode "$root/tests/hung-window.c" -luser32 -lgdi32
compile "$out/netdrive-test.exe" "$root/tests/netdrive.c" -lmpr -ladvapi32
compile "$out/netbrowse-test.exe" "$root/tests/netbrowse.c" -lmpr
compile "$out/netshare-test.exe" "$root/tests/netshare.c" -lnetapi32 -ladvapi32 -lole32 -loleaut32
compile "$out/inherit-source-test.exe" "$root/tests/inherit-source.c" -ladvapi32
compile "$out/home-rights-test.exe" -municode "$root/tests/home-rights.c" -ladvapi32
compile "$out/class-probe.exe" -municode "$root/prefix/class-probe.c" -lole32 -luuid

compile "$out/display-test.exe" -s "$root/tests/display.c" -luxtheme -lgdi32
compile "$out/dpi-metrics-test.exe" -s "$root/tests/dpi-metrics.c" -luxtheme -lcomctl32 -lgdi32 -luser32
compile "$out/char-widths-dpi-test.exe" -s "$root/tests/char-widths-dpi.c" -lgdi32 -luser32
compile "$out/text-bits-dpi-test.exe" -s "$root/tests/text-bits-dpi.c" -lgdi32 -luser32
compile "$out/caption-glyph-dpi-test.exe" -s "$root/tests/caption-glyph-dpi.c" -luxtheme -lgdi32 -luser32
compile "$out/theme-sys96-test.exe" -s "$root/tests/theme-sys96.c" -luxtheme -lgdi32 -luser32
compile "$out/window-metrics-dpi-test.exe" -s "$root/tests/window-metrics-dpi.c" -ladvapi32 -lgdi32 -luser32

for name in start-button start-sizing start-metrics theme-font theme-text-shadow theme-metrics classic-fonts font-profile taskbar-background clock-theme scrollbar-theme rebar-theme rebar-gripper rebar-tail reference-metrics shell-layout caption-text nonclient-caption caption-icons gradient-clip halftone-clip clock-metrics clock-pixels taskbar-text theme-part-pixels window-theme-empty theme-props resource-languages theme-parent-background; do
    compile "$out/$name-test.exe" -municode "$root/tests/$name.c" -luxtheme -lgdi32
done

compile "$out/shell-names-test.exe" -municode "$root/tests/shell-names.c" -ladvapi32
compile "$out/desktop-icons.exe" -municode "$root/tests/desktop-icons.c" -ladvapi32 -lshell32
compile "$out/file-icons-test.exe" -municode "$root/tests/file-icons.c" -lshell32 -lole32 -ladvapi32
compile "$out/desktop-items-test.exe" -municode "$root/tests/desktop-items.c" -luser32 -lshell32 -lshlwapi -lole32 -luuid
compile "$out/text-widths-test.exe" -municode "$root/tests/text-widths.c" -lgdi32 -luser32
compile "$out/folder-icons-test.exe" -municode "$root/tests/folder-icons.c" -lshell32 -lole32 -luuid
compile "$out/desktop-menu-test.exe" -municode "$root/tests/desktop-menu.c" -lshell32 -lole32 -luuid -ladvapi32 -luser32
compile "$out/recycle-test.exe" -municode "$root/tests/recycle.c" -lshell32 -lshlwapi -lole32 -luuid -ladvapi32
compile "$out/hotplug-probe.exe" "$root/tests/hotplug-probe.c" -luser32 -lshell32
compile "$out/security-time-test.exe" -municode "$root/tests/security-time.c" -ladvapi32
compile "$out/reg-dump-test.exe" -municode "$root/tests/reg-dump.c" -ladvapi32
compile "$out/string-id-test.exe" -municode "$root/tests/string-id.c"
compile "$out/ole-clipboard-thread-test.exe" "$root/tests/ole-clipboard-thread.c" -lole32
compile "$out/uniscribe-thread-test.exe" "$root/tests/uniscribe-thread.c" -lusp10 -lgdi32
compile "$out/transparent-shrink-test.exe" -municode "$root/tests/transparent-shrink.c" -lmsimg32 -lgdi32
compile "$out/transparent-blt-targets-test.exe" "$root/tests/transparent-blt-targets.c" -lgdi32 -luser32
compile "$out/cursor-while-drawing-test.exe" "$root/tests/cursor-while-drawing.c" -lgdi32 -luser32
compile "$out/registry-saved-test.exe" "$root/tests/registry-saved.c" -ladvapi32
compile "$out/find-file-names-test.exe" "$root/tests/find-file-names.c"
compile "$out/com-server-start-test.exe" "$root/tests/com-server-start.c" -lole32 -luuid -ladvapi32
compile "$out/shell-counters-test.exe" "$root/tests/shell-counters.c"
compile "$out/suspend-while-calling-test.exe" "$root/tests/suspend-while-calling.c"
compile "$out/visible-region-changes-test.exe" "$root/tests/visible-region-changes.c" -lgdi32 -luser32

compile "$out/nonclient-theme-test.exe" -municode "$root/tests/nonclient-theme.c" -luxtheme -lgdi32

compile "$out/print-jobs-test.exe" "$root/tests/print-jobs.c" -lwinspool
compile "$out/print-changes-test.exe" "$root/tests/print-changes.c" -lwinspool
compile "$out/print-list-test.exe" "$root/tests/print-list.c"
compile "$out/scroll-bar-repaint-test.exe" "$root/tests/scroll-bar-repaint.c" -lgdi32 -luser32
compile "$out/mui-file-of-module-test.exe" "$root/tests/mui-file-of-module.c" -luser32
compile "$out/time-zone-lookup-test.exe" "$root/tests/time-zone-lookup.c"
compile "$out/callback-context-test.exe" -municode -Wno-unused-parameter -std=gnu11 "$root/tests/callback-context.c" -luser32
compile "$out/handle-groups-test.exe" -municode "$root/tests/handle-groups.c" -luser32
compile "$out/metrics-cache-test.exe" "$root/tests/metrics-cache.c" -municode -lgdi32 -luser32
compile "$out/font-cache-test.exe" "$root/tests/font-cache.c" -municode -lgdi32 -luser32
compile "$out/caption-change-test.exe" "$root/tests/caption-change.c" -lgdi32 -luser32
compile "$out/task-titles-test.exe" "$root/tests/task-titles.c" -municode -luser32
compile "$out/console-frame-test.exe" "$root/tests/console-frame.c" -municode -lgdi32 -luser32
compile "$out/window-order-test.exe" -municode "$root/tests/window-order.c" -luser32
compile "$out/paint-visible-test.exe" "$root/tests/paint-visible.c" -lgdi32 -luser32
compile "$out/registry-values-list-test.exe" "$root/tests/registry-values-list.c"
compile "$out/dll-overrides-change-test.exe" "$root/tests/dll-overrides-change.c"
compile "$out/theme-parts-test.exe" "$root/tests/theme-parts.c" -luxtheme -lgdi32 -luser32
compile "$out/theme-file-class-test.exe" "$root/tests/theme-file-class.c" -luxtheme -lgdi32 -luser32

# Synthetic strings exercise the source parser without reading theme assets.
python3 "$root/tests/font_parser.py"

# Self-authored activation manifest selects the public v6 Button API on XP.
"${MINGW_WINDRES:-i686-w64-mingw32-windres}" -I "$root/tests" \
    "$root/tests/classic-start-sizing.rc" "$out/classic-start-sizing-res.o"
compile "$out/classic-start-sizing-test.exe" -municode \
    "$root/tests/classic-start-sizing.c" "$out/classic-start-sizing-res.o" \
    -luxtheme -lcomctl32 -lgdi32
compile "$out/wallpaper-style-test.exe" -municode "$root/tests/wallpaper-style.c" -luser32 -lgdi32 -ladvapi32
compile "$out/wizard-title-test.exe" -municode "$root/tests/wizard-title.c" -lcomctl32 -luser32
compile "$out/richedit-face-test.exe" -municode "$root/tests/richedit-face.c" -lgdi32 -luser32
compile "$out/propsheet-actctx-test.exe" -municode "$root/tests/propsheet-actctx.c" -luser32 -lkernel32
compile "$out/msxml-load-dispatch-test.exe" -municode "$root/tests/msxml-load-dispatch.c" -lole32 -loleaut32
compile "$out/msxml-dtd-defaults-test.exe" -municode "$root/tests/msxml-dtd-defaults.c" -lole32 -loleaut32
compile "$out/text-line-feed-test.exe" -municode "$root/tests/text-line-feed.c" -lgdi32 -luser32
compile "$out/unc-zone-test.exe" -municode "$root/tests/unc-zone.c" -lurlmon -lole32
compile "$out/activation-filter-test.exe" "$root/tests/activation-filter.c" -lole32
compile "$out/attach-input-test.exe" "$root/tests/attach-input.c"
compile "$out/blank-controls-test.exe" "$root/tests/blank-controls.c" -lgdi32
compile "$out/bold-shades-test.exe" "$root/tests/bold-shades.c" -lgdi32
compile "$out/button-erase-test.exe" "$root/tests/button-erase.c" -lcomctl32 -lgdi32
compile "$out/button-ideal-size-test.exe" "$root/tests/button-ideal-size.c" -lcomctl32 -luxtheme -lgdi32
compile "$out/button-text-test.exe" "$root/tests/button-text.c" -lcomctl32 -luxtheme -lgdi32
compile "$out/combo-heights-test.exe" "$root/tests/combo-heights.c" -lcomctl32 -lgdi32
compile "$out/combo-hint-test.exe" "$root/tests/combo-hint.c" -lcomctl32 -lgdi32
compile "$out/combo-states-test.exe" "$root/tests/combo-states.c" -lcomctl32 -luxtheme -lgdi32
compile "$out/control-versions-test.exe" "$root/tests/control-versions.c" -lcomctl32
compile "$out/defer-window-pos-test.exe" "$root/tests/defer-window-pos.c" -lgdi32
compile "$out/dialog-cues-test.exe" "$root/tests/dialog-cues.c" -lgdi32
compile "$out/dialog-first-focus-test.exe" "$root/tests/dialog-first-focus.c"
compile "$out/file-dialogs-test.exe" "$root/tests/file-dialogs.c" -lcomdlg32 -lole32 -luuid
compile "$out/font-shades-test.exe" "$root/tests/font-shades.c" -lgdi32
compile "$out/font-widths-test.exe" "$root/tests/font-widths.c" -lgdi32
compile "$out/glyph-places-test.exe" "$root/tests/glyph-places.c" -lgdi32
compile "$out/hook-bitness-test.exe" "$root/tests/hook-bitness.c"
compile "$out/hook-bitness-test.dll" -shared -Wl,--kill-at -DHOOK_DLL "$root/tests/hook-bitness.c" -luser32
compile "$out/internet-folder-test.exe" "$root/tests/internet-folder.c" -lshlwapi -lole32
compile "$out/libraries-test.exe" "$root/tests/libraries.c" -lole32
compile "$out/linux-services-test.exe" "$root/tests/linux-services.c"
compile "$out/menu-popup-layout-test.exe" "$root/tests/menu-popup-layout.c" -lgdi32
compile "$out/msgbox-sweep-test.exe" "$root/tests/msgbox-sweep.c" -lgdi32
compile "$out/process-window-info-test.exe" "$root/tests/process-window-info.c"
compile "$out/security-info-test.exe" "$root/tests/security-info.c"
compile "$out/shell-dlg-sizes-test.exe" "$root/tests/shell-dlg-sizes.c" -lgdi32
compile "$out/small-functions-test.exe" "$root/tests/small-functions.c" -lole32 -luuid
compile "$out/text-break-test.exe" "$root/tests/text-break.c" -lgdi32
compile "$out/token-attributes-test.exe" "$root/tests/token-attributes.c" -lntdll
compile "$out/toolbar-sizes-test.exe" "$root/tests/toolbar-sizes.c" -lcomctl32 -luxtheme -lgdi32
compile "$out/url-fixup-test.exe" "$root/tests/url-fixup.c"
compile "$out/url-kinds-test.exe" "$root/tests/url-kinds.c" -lshlwapi
compile "$out/window-context-test.exe" "$root/tests/window-context.c"
compile "$out/zone-actions-test.exe" "$root/tests/zone-actions.c" -lurlmon -lole32
# NtCurrentTeb() reads %gs:0x30, which GCC takes for a read near address zero.
compile "$out/gs-base-test.exe" -Wno-unused-parameter -Wno-array-bounds "$root/tests/gs-base.c"
