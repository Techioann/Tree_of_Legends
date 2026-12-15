"""Shop repair UI helper for single-player PIE (WB_Shop slot buttons driven by GetShopSlotState).
    py "<project>/Tests/Shop/RepairUI.py" <mode>
Modes:
  wornwood  - equip Wooden (Wa) at 40 durability, money 0, open WB_Shop  -> expect "REPAIR FREE" on Wa, "BUY" (disabled) on Sw
  worniron  - equip Iron (Sw) at 30 durability, money 12, open WB_Shop   -> expect "REPAIR $5" on Sw, "FREE" on Wa
  close     - remove WB_Shop widgets, restore money 0 and Wooden at 100
Then check the texts with SlateInspector WaitFor / Snapshot (the slot Tick sets them on the next frame)."""
import sys, unreal
mode = sys.argv[1] if len(sys.argv) > 1 else 'wornwood'
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
pc = unreal.GameplayStatics.get_player_controller(world, 0)
pawn = unreal.GameplayStatics.get_player_character(world, 0)
cut = pawn.get_component_by_class(unreal.TOLCutTraceComponent)
stats = pawn.get_component_by_class(unreal.load_class(None, '/Game/Blueprints/Components/BPC_PlayerStats.BPC_PlayerStats_C'))
table = unreal.load_asset('/Game/Data/DT_Axe.DT_Axe')
shop_cls = unreal.load_class(None, '/Game/UI/Shop/WB_Shop.WB_Shop_C')
lib = unreal.get_default_object(unreal.load_class(None, '/Script/UMG.WidgetBlueprintLibrary'))

def set_money(v):
    stats.call_method('Money ADD', (v - float(stats.get_editor_property('Money Current')),))

def close():
    found = lib.call_method('GetAllWidgetsOfClass', (world, shop_cls, False))
    for w in (found[0] if isinstance(found, tuple) else found) or []:
        w.remove_from_parent()

close()
if mode == 'close':
    set_money(0)
    cut.equip_axe(unreal.DataTableRowHandle(data_table=table, row_name='Wa'), 100.0)
else:
    row, dur, money = ('Wa', 40.0, 0) if mode == 'wornwood' else ('Sw', 30.0, 12)
    cut.equip_axe(unreal.DataTableRowHandle(data_table=table, row_name=row), dur)
    set_money(money)
    w = lib.call_method('Create', (world, shop_cls, pc))
    w.add_to_viewport()
unreal.log('RepairUI: ' + mode)
