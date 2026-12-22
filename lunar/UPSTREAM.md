# Merging upstream brave-core

Lunar's own code lives in `lunar/` and new files under `chromium_src/`;
those rarely conflict. Conflicts come from the Brave files below, which we
edit in place. Every edit is marked with a `Lunar` comment.

## Routine

1. Commit Lunar work on `lunar`.
2. `git fetch upstream --tags` and merge the new Brave tag into `lunar`.
3. Resolve conflicts (list below), then `npm run sync` to apply patches.
4. Incremental dev build: compile errors point at renamed Chromium APIs,
   usually in `chromium_src/` overrides or `lunar/browser/`.
5. Release build (see the build recipe), install, smoke-test.

## Brave files we edit

- Branding: `app/theme/brave/**` (icons, BRANDING*),
  `build/commands/lib/branding.js`, `components/**/product*.icon`,
  `components/brave_shields/resources/icon*.png`,
  `components/resources/*/favicon_ntp_*.png`.
- Build: `build/config.gni` (profile dir, no Sparkle),
  `build/commands/lib/buildArgs.ts` (imports `lunar/build/lunar_defaults.gni`),
  `build/commands/lib/start.js`, `brave_paks.gni`, `app/BUILD.gn`,
  `app/vector_icons/BUILD.gn`, `components/vector_icons/BUILD.gn`,
  `ui/webui/resources/BUILD.gn`, `resources/resource_ids.spec`,
  `browser/sources.gni`, `browser/ui/BUILD.gn`, `browser/profiles/BUILD.gn`,
  `browser/brave_stats/buildflags.gni`.
- Startup and prefs: `browser/brave_browser_process_impl.cc`,
  `browser/brave_local_state_prefs.cc` (Tor off by default),
  `browser/brave_profile_prefs.cc` (Rover prefs),
  `browser/profiles/brave_profile_manager.cc`,
  `browser/browser_context_keyed_service_factories.cc`,
  `browser/brave_content_browser_client.cc`, `browser/brave_tab_helpers.cc`.
- UI: `browser/ui/brave_browser_actions.cc` (Notes, Rover),
  `browser/ui/browser_window/internal/*`, `browser/ui/sidebar/*`,
  `browser/ui/views/side_panel/*`, `browser/ui/views/sidebar/*`,
  `browser/ui/views/tabs/brave_browser_tab_strip_controller.cc`,
  `browser/ui/views/toolbar/brave_toolbar_view.cc`,
  `browser/ui/tabs/brave_tab_menu_model.cc`,
  `browser/ui/toolbar/app_menu_icons.cc`,
  `browser/ui/toolbar/brave_bookmark_context_menu_controller.*`,
  `components/sidebar/browser/*`.
- New tab page: `browser/resources/brave_new_tab_page_refresh/BUILD.gn`,
  `browser/ui/webui/brave_new_tab_page_refresh/*`.
- Features: `components/brave_shields/core/common/features.cc` (Shred on),
  `components/p3a/p3a_service.cc`.
- Chromium overrides we edit: `chromium_src/chrome/browser/profiles/`,
  `renderer_context_menu/`, `ui/webui/chrome_web_ui_*`,
  `components/bookmarks/browser/bookmark_utils.cc`.
- Patch and rewrite: `patches/chrome-browser-ui-webui-side_panel-bookmarks-bookmarks_page_handler.cc.patch`,
  `rewrite/chrome/browser/ui/webui/side_panel/bookmarks/bookmarks_page_handler.cc.yaml`.

## Not available to Lunar

Brave's component server (`go-updater.brave.com`) needs Brave's private
service key, so Tor and Shields list components can't download. Tor is off
by default; Shields lists are added as custom subscriptions.
