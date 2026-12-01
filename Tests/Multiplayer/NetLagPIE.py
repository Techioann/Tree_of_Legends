"""Emulated internet lag for every PIE world (server and clients), like a real Steam game. Cmd box:
    py "<project>/Tests/Multiplayer/NetLagPIE.py" [lag_ms] [variance_ms] [loss_pct]   (default 60 25 1; 0 0 0 = off)
Development builds only (NetEmulation); lasts until PIE stops."""
import unreal, sys

a = sys.argv[1:]
lag, var, loss = (int(a[i]) if len(a) > i else d for i, d in enumerate((60, 25, 1)))
n = 0
for w in unreal.ObjectIterator(unreal.World):
    try:
        if 'UEDPIE' in w.get_path_name() and unreal.GameplayStatics.get_game_instance(w):
            unreal.SystemLibrary.execute_console_command(w, 'Net PktLag=%d PktLagVariance=%d PktLoss=%d' % (lag, var, loss))
            n += 1
    except Exception:
        pass
unreal.log('NetLagPIE: lag %d ms +-%d, loss %d%% on %d worlds' % (lag, var, loss, n))
