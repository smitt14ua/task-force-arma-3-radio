#include "script_component.hpp"

/*
  Name: TFAR_static_radios_fnc_setVolume

  Author: Dedmen
    sets the static radio's volume

  Arguments:
    0: the weaponholder containing the radio <OBJECT>
    1: selected volume <SCALAR>

  Return Value:
    None

  Example:
    ["TFAR_anprc_152_3",1] call TFAR_static_radios_fnc_setVolume;

  Public: Yes
*/

params ["_radioContainer","_volume"];

CBA_SETTINGS_GUARD(TFAR_static_radios_fnc_setVolume);

private _radio_id = _radioContainer call TFAR_static_radios_fnc_instanciatedRadio;

if (_radio_id call TFAR_fnc_isLRRadio) then {
    _radio_id = [_radio_id, "radio_settings"];
};
[_radio_id, _volume] call TFAR_fnc_setRadioVolume;

if (_volume+10 > (missionNamespace getVariable ["TF_speakerDistance", 20])) then { //If volume is bigger than normal hearing Range.. Increase hearing range.
    missionNamespace setVariable ["TF_speakerDistance",_volume+20,true];
};
