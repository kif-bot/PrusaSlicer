# Printer/print/material profiles per printer key, for both versions. Sourced by the run scripts.
# Usage: profiles <version 297|30> <printer key>; sets P_PRINTER, P_PRINT, P_MATERIAL, P_EXTRA.
profiles() {
  P_EXTRA=""
  case "$1:$2" in
    297:mk4s) P_PRINTER="Original Prusa MK4S HF0.4 nozzle"; P_PRINT="0.20mm SPEED @MK4S HF0.4"; P_MATERIAL="Prusament PLA @MK4S HF0.4";;
    297:custom) P_PRINTER="Original Prusa i3 MK2.5S"; P_PRINT="0.20mm NORMAL"; P_MATERIAL="Prusament PLA";;
    297:mk39) P_PRINTER="Original Prusa MK3.9 0.4 nozzle"; P_PRINT="0.20mm SPEED @MK4IS 0.4"; P_MATERIAL="Prusament PLA @PGIS";;
    297:c1)   P_PRINTER="Prusa CORE One HF0.4 nozzle"; P_PRINT="0.20mm SPEED @COREONE HF0.4"; P_MATERIAL="Prusament PLA @COREONE HF0.4";;
    297:c1l)  P_PRINTER="Prusa CORE One L HF0.4 nozzle"; P_PRINT="0.20mm SPEED @COREONEL HF0.4"; P_MATERIAL="Prusament PLA @COREONE HF0.4";;
    297:xl)   P_PRINTER="Original Prusa XL 0.4 nozzle"; P_PRINT="0.20mm SPEED @XL 0.4"; P_MATERIAL="Prusament PLA @XL";;
    297:mini) P_PRINTER="Original Prusa MINI & MINI+"; P_PRINT="0.20mm SPEED @MINI"; P_MATERIAL="Prusament PLA";;
    # 3.0 lists only the HF0.4 variant for MK4S, CORE One and CORE One L; 2.9.7 uses the same.
    30:mk4s) P_PRINTER="Prusa MK4S 0.4 HF"; P_PRINT="0.20mm SPEED @MK4S 0.4HF"; P_MATERIAL="Prusament PLA @MK4S HF0.4@MK4S 0.4";;
    30:custom) P_PRINTER="Prusa MK2.5S 0.4"; P_PRINT="0.20mm NORMAL @MK2.5 0.4"; P_MATERIAL="Prusament PLA @MK2.5_MK3 0.4";;
    30:mk39) P_PRINTER="Prusa MK3.9 0.4"; P_PRINT="0.20mm SPEED @MK4 0.4"; P_MATERIAL="Prusament PLA @MK4 0.4";;
    30:c1)   P_PRINTER="Prusa CORE One & One+ 0.4 HF"; P_PRINT="0.20mm SPEED @COREONE 0.4HF"; P_MATERIAL="Prusament PLA @COREONE HF0.4@COREONE 0.4";;
    30:c1l)  P_PRINTER="Prusa CORE One L & L+ 0.4 HF"; P_PRINT="0.20mm SPEED @COREONEL 0.4HF"; P_MATERIAL="Prusament PLA @COREONE HF0.4@COREONE 0.4";;
    30:xl)   P_PRINTER="Prusa XL 0.4"; P_PRINT="0.20mm"; P_MATERIAL="Prusament PLA @XL 0.4";;
    30:mini) P_PRINTER="Prusa MINI & MINI+ 0.4"; P_PRINT="0.20mm SPEED @MINI 0.4"; P_MATERIAL="Prusament PLA @MINI 0.4";;
    *) echo "no profiles for $1:$2" >&2; return 1;;
  esac
  # "custom": the MK2.5S has no entry in the printer gantry geometries in either version (no
  # printer_models entry in 3.0, its printer_notes match no regex), so both use the generic
  # extruder_clearance_radius/height model, as for a user's custom printer.
  return 0
}
