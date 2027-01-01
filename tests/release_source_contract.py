"""Check the actual runtime integration sites as well as helper-unit tests."""
from pathlib import Path
root=Path(__file__).resolve().parents[1]
main=(root/'source/main.cpp').read_text(encoding='utf-8')
bridge=(root/'source/runtime/platform/feature_guest.inc').read_text(encoding='utf-8')
text=bridge[bridge.index('case H_FeatureText:'):bridge.index('case H_DifficultyInit:')]
assert 'TitleTextOverride(language,index)' in text and 'retCdecl(s,gFeatureStrings)' in text
assert 'gPs2Layout' not in text and 'InitializeTitleTextSlots(strings,sizeof strings)' in bridge
assert '"PRESS A"' not in bridge and '"PRESS + BUTTON"' not in bridge
intro=main[main.index('static bool showStartupWarning(){'):main.index('static void showGameLoadingScreen(){')]
assert 'LoadNamedMenuTexture(std::string(gAssetRoot)+"/GFX/FE/LOAD_ENB.xmf","LENB")' in intro
assert intro.index('LoadNamedMenuTexture')<intro.index('const uint64_t start=armGetSystemTick()')
assert 'loading.ok&&uploadMenuTexture(5,loading)&&presentStartupScreen()' in intro
assert 'gIntroHandoff.Begin(guestDrawCalls())' in intro
assert main.count('const bool bootSplash=showStartupWarning();')==1
assert 'BootCoverQuads' not in main and 'presentStartupScreen(true)' not in main
assert 'attract.Apply(port,buttons,mode,family,gHostMenuOpen,gControllerEpoch,st)' in main
ach=(root/'source/runtime/platform/achievements.inc').read_text(encoding='utf-8')
page=ach[ach.index('static void achPageFrame(){'):] if 'static void achPageFrame(){' in ach else ach[ach.index('static void achPageFrame() {'):]
assert 'AppendHostMenuHints(c.q,' in page and 'tui::Hints(c,' not in page
print('PASS authoritative title/idle input; static original LOAD_ENB decoded before intro clock and uploaded once; no port bar animation; one-shot handoff; achievements shares Profiles/Settings footer renderer')
