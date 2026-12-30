import { useEffect, useState } from 'react';
import { api } from './api';
import type { NativeStorePresetResponse } from './api';
import NativeStoreV2DraftEditor from './NativeStoreV2DraftEditor';
import NativeStoreV2LayoutMap from './NativeStoreV2LayoutMap';

export default function NativeStoreLayoutManager() {
  const [state, setState] = useState<NativeStorePresetResponse | null>(null);
  const [view, setView] = useState<'original' | 'flexible' | null>(null);
  const [tabId, setTabId] = useState('');
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState('');
  const [notice, setNotice] = useState('');
  async function load() {
    try {
      const next = await api.nativeStorePreset();
      setState(next); setError('');
      setView(current => current || (next.activePreset === 'flexible' ? 'flexible' : 'original'));
    } catch (failure) { setError(failure instanceof Error ? failure.message : 'Could not load layouts.'); }
  }
  useEffect(() => { void load(); }, []);
  async function activate(preset: 'original' | 'flexible') {
    if (!state || busy) return;
    setBusy(true); setError(''); setNotice('');
    try {
      setState(await api.selectNativeStorePreset(state.revision, preset));
      setNotice(`${preset === 'original' ? 'Original preset' : 'Saved flexible layout'} activated. Store will use it when it next loads the catalog.`);
    } catch (failure) {
      setError(failure instanceof Error ? failure.message : 'Could not activate layout.');
    } finally { setBusy(false); }
  }
  const tab = state?.tabs.find(tab => tab.id === tabId && tab.visible) || state?.tabs.find(tab => tab.visible);
  return <div className="native-store-v2 native-store-editor">
    <section className="surface-panel">
      <div className="native-store-heading"><h3>Store layout</h3><span>{!state ? 'Loading…' : state.activePreset === 'legacy' ? 'Legacy cards active' : state.activePreset === 'original' ? 'Original preset active' : 'Flexible layout active'}</span></div>
      <p>Original is a preset using the same renderer as Flexible. Switching presets keeps your saved flexible layout and draft intact.</p>
      <div className="panel-actions">
        <button className={`btn btn-small ${view === 'original' ? 'btn-primary' : 'btn-soft'}`} disabled={busy} onClick={() => setView('original')}>Original preset</button>
        <button className={`btn btn-small ${view === 'flexible' ? 'btn-primary' : 'btn-soft'}`} disabled={busy} onClick={() => setView('flexible')}>Flexible editor</button>
        <button className="btn btn-soft btn-small" disabled={busy} onClick={() => void load()}>Reload layout status</button>
        {state?.flexibleAvailable && state.activePreset !== 'flexible' && <button className="btn btn-primary btn-small" disabled={busy} onClick={() => void activate('flexible')}>Use saved flexible layout</button>}
      </div>
    </section>
    {error && <div className="alert" role="alert">{error} Reload layout status before retrying if another publication changed it.</div>}
    {notice && <div className="native-store-notice" role="status">{notice}</div>}
    {state && view === 'original' && <>
      <section className="surface-panel">
        <div className="native-store-heading"><h3>Original preset</h3><span>{state.activePreset === 'original' ? 'Published' : 'Preview · not active'}</span></div>
        <p>Five original tabs with a six-game carousel, wide banners, mosaics and shelves from your catalog.</p>
        <div className="panel-actions">
          <button className="btn btn-primary btn-small" disabled={busy || state.activePreset === 'original'} onClick={() => void activate('original')}>{state.activePreset === 'original' ? 'Original preset active' : 'Publish Original preset'}</button>
          {state.tabs.filter(tab => tab.visible).map(tab => <button key={tab.id} className="btn btn-soft btn-small" onClick={() => setTabId(tab.id)}>{tab.label}</button>)}
        </div>
      </section>
      <NativeStoreV2LayoutMap catalog={state.tabs.find(t=>t.id==='original-browse')?.sections.find(s=>s.id==='original-grid-browse')?.items} tab={tab} preview={tab} onSelect={() => {}} readOnly />
    </>}
    {state && <div hidden={view !== 'flexible'}><NativeStoreV2DraftEditor onBack={() => setView('original')} backLabel="Original preset" legacyControls={false} onActiveChanged={() => void load()} /></div>}
  </div>;
}
