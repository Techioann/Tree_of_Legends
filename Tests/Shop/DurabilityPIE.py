"""Shop durability test (DT_Axe "Durability" column -> WB_ShopAxeSlot Txt_Durability and BuyAxe).
Run from the editor Cmd box during single-player PIE:
    py "<project>/Tests/Shop/DurabilityPIE.py"
For a meaningful check give the tested row a durability other than 100 first (the C++ fallback is 100).
Checks, for every DT_Axe row:
  - a WB_ShopAxeSlot with AxeRowName = row shows the row's durability in Txt_Durability,
  - buying that row (BuyAxe, money topped up) sets CutTrace ToolDurability to the row's durability,
and that a missing row shows "-". Restores the equipped axe, its durability and the money afterwards.
Writes Saved/ShopDurabilityPIEResults.json. Only touches the PIE world."""
import unreal, json
from pathlib import Path
out = Path(unreal.Paths.project_saved_dir()) / 'ShopDurabilityPIEResults.json'
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_game_world()
pc = unreal.GameplayStatics.get_player_controller(world, 0)
pawn = unreal.GameplayStatics.get_player_character(world, 0)
cut = pawn.get_component_by_class(unreal.TOLCutTraceComponent)
stats_cls = unreal.load_class(None, '/Game/Blueprints/Components/BPC_PlayerStats.BPC_PlayerStats_C')
stats = pawn.get_component_by_class(stats_cls)
table = unreal.load_asset('/Game/Data/DT_Axe.DT_Axe')
slot_cls = unreal.load_class(None, '/Game/UI/Shop/WB_ShopAxeSlot.WB_ShopAxeSlot_C')
DTL = unreal.DataTableFunctionLibrary
row_names = [str(n) for n in DTL.get_data_table_row_names(table)]
# Column values come back in row order; the column is found by its display name ("Durability").
durabilities = [float(v) for v in DTL.get_data_table_column_as_string(table, 'Durability')]
rows = list(zip(row_names, durabilities))

def money():
    return stats.get_editor_property('Money Current')

def set_money(v):
    stats.call_method('Money ADD', (v - money(),))

def slot_text(row_name):
    # unreal.WidgetBlueprintLibrary is not exposed in this editor's Python; call Create on its CDO instead.
    lib = unreal.get_default_object(unreal.load_class(None, '/Script/UMG.WidgetBlueprintLibrary'))
    w = lib.call_method('Create', (world, slot_cls, pc))
    w.set_editor_property('AxeRowName', row_name)
    w.add_to_viewport()  # builds the Slate widget -> PreConstruct fills the texts
    t = str(w.get_editor_property('Txt_Durability').get_text())
    w.remove_from_parent()
    return t

def fmt(v):
    return str(int(v)) if float(v).is_integer() else str(v)

orig_row = cut.get_editor_property('AxeData')
orig_dur = cut.get_editor_property('ToolDurability')
orig_money = money()
r = {'rows': [], 'checks': []}
try:
    for rn, want in rows:
        e = {'row': rn, 'dt_durability': want}
        e['slot_text'] = slot_text(rn)
        e['slot_ok'] = e['slot_text'] == fmt(want)
        handle = unreal.DataTableRowHandle(data_table=table, row_name=rn)
        if str(cut.get_editor_property('AxeData').row_name) == rn:
            # BuyAxe refuses the equipped row; equip a different one first (server side, no money).
            other = next(n for n, _ in rows if n != rn)
            cut.equip_axe(unreal.DataTableRowHandle(data_table=table, row_name=other), 1.0)
        set_money(100000)
        cut.buy_axe(handle)
        e['equipped'] = str(cut.get_editor_property('AxeData').row_name)
        e['tool_durability'] = cut.get_editor_property('ToolDurability')
        e['buy_ok'] = e['equipped'] == rn and abs(e['tool_durability'] - want) < 1e-6
        r['rows'].append(e)
    r['missing_slot_text'] = slot_text('NoSuchAxe_Test')
    r['missing_ok'] = r['missing_slot_text'] == '-'
finally:
    if orig_row.data_table:
        cut.equip_axe(orig_row, orig_dur)
    set_money(orig_money)
    r['restored'] = {'row': str(cut.get_editor_property('AxeData').row_name),
                     'durability': cut.get_editor_property('ToolDurability'), 'money': money()}
ok = all(e['slot_ok'] and e['buy_ok'] for e in r['rows']) and r.get('missing_ok', False)
r['result'] = 'PASS' if ok else 'FAIL'
out.write_text(json.dumps(r, indent=1, default=str))
unreal.log('ShopDurabilityPIE: ' + r['result'])
