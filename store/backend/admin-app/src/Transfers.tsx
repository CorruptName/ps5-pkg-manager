import {useEffect, useRef, useState} from 'react';
import {api} from './api';
import type {AdminTransfer} from './api';

const message = (e: unknown) => e instanceof Error ? e.message : 'Request failed.';
const amount = (n: number) => `${(n / 1073741824).toFixed(2)} GB`;
export default function Transfers() {
  const [items, setItems] = useState<AdminTransfer[]>([]);
  const [error, setError] = useState('');
  const [notice, setNotice] = useState('');
  const [busy, setBusy] = useState(false);
  const [loaded, setLoaded] = useState(false);
  const updating = useRef(false);
  const generation = useRef(0);
  useEffect(() => {
    let disposed = false;
    let timer: ReturnType<typeof setTimeout>;
    async function poll() {
      if (!updating.current) {
        try {
          const observedGeneration = generation.current;
          const data = await api.transfers();
          if (!disposed && !updating.current && observedGeneration === generation.current) {setItems(data.items); setError(''); setLoaded(true);}
        } catch (e) {if (!disposed) setError(message(e));}
      }
      if (!disposed) timer = setTimeout(poll, 3000);
    }
    void poll();
    return () => {disposed = true; clearTimeout(timer);};
  }, []);
  async function act(action: () => Promise<string>) {
    if (updating.current) return;
    generation.current++; updating.current = true; setBusy(true); setError(''); setNotice('');
    try {setNotice(await action()); setItems((await api.transfers()).items);}
    catch (e) {setError(message(e));}
    finally {updating.current = false; setBusy(false);}
  }
  const clearIds = items.filter(item => item.canClear).map(item => item.id);
  return <section className="panel">
    <h2>Transfers</h2>
    <p>Server transfer records update every three seconds. “Transfer finished” means the package was delivered, not that the console finished installing it.</p>
    <div className="panel-actions">
      <button className="btn btn-soft" disabled={busy || !clearIds.length} onClick={() => {
        if (!window.confirm(`Clear ${clearIds.length} finished, failed or canceled transfer records? Packages and installed games will not be deleted.`)) return;
        void act(async () => {const result = await api.clearHistory(clearIds);
          return `Cleared ${result.removed} records.${result.skipped ? ` ${result.skipped} changed or were already removed and were kept/skipped.` : ''}`;});
      }}>Clear finished/canceled history ({clearIds.length})</button>
    </div>
    {error && <div className="alert" role="alert">{error}</div>}
    {notice && <p role="status">{notice}</p>}
    {!loaded && !error && <p>Loading transfers…</p>}
    {loaded && !items.length && <p>No transfer history.</p>}
    <div className="table-scroll"><table><thead><tr>
      <th>GAME</th><th>CONSOLE</th><th>STATUS</th><th>TRANSFERRED</th><th>ACTION</th>
    </tr></thead><tbody>{items.map(item => <tr key={item.id}>
      <td>{item.name}<br /><small>{item.platform}</small></td>
      <td title={item.consoleId}>{item.consoleId.slice(0, 8)}…</td>
      <td>{item.stalled ? 'Stalled' : item.phase === 'submitted' ? 'Transfer finished' : item.phase}
        {item.error && <p>{item.error}</p>}</td>
      <td>{item.progress}%<br /><small>{amount(item.bytes)} / {amount(item.total)}</small></td>
      <td>{item.canCancelStalled && <button className="btn btn-soft btn-small" disabled={busy} onClick={() => {
        if (!window.confirm(`Cancel the stalled transfer for ${item.name}? This stops that transfer from resuming; it does not uninstall the game.`)) return;
        void act(async () => {await api.cancelStalled(item.id); return 'Stalled transfer canceled.';});
      }}>Cancel stalled transfer</button>}</td>
    </tr>)}</tbody></table></div>
    {items.length === 500 && <p>Showing the newest 500 records. Clearing finished history reveals older entries.</p>}
  </section>;
}
