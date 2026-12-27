#pragma once
// Model, parameter and setting names from the HX Edit installed on this PC (hxedit_import.cpp).

bool hxEditInstalled();
// Builds models.tsv and catalog.json.gz in the data folder when they are missing or HX Edit was
// updated. True: new files were written (call models::begin() if the bridge is already running).
bool importNames();
