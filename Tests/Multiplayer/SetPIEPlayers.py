"""Sets the number of PIE players (LevelEditorPlaySettings.PlayNumberOfClients) - MCP ObjectTools.set_properties cannot.
Stop PIE first, then from the editor Cmd box:  py "<project>/Tests/Multiplayer/SetPIEPlayers.py" 3   (restore with 2)"""
import unreal, sys
n = int(sys.argv[1]) if len(sys.argv) > 1 else 2
s = unreal.load_object(None, '/Script/UnrealEd.Default__LevelEditorPlaySettings')
s.set_editor_property('PlayNumberOfClients', n)
unreal.log('SetPIEPlayers: PlayNumberOfClients=%d' % s.get_editor_property('PlayNumberOfClients'))
