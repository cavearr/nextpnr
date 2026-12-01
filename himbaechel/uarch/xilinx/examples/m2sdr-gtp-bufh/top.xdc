set_property PACKAGE_PIN C18 [get_ports clk100]
set_property IOSTANDARD LVCMOS33 [get_ports clk100]
create_clock -period 10.000 -name clk100 [get_ports clk100]

set_property PACKAGE_PIN AB15 [get_ports user_led]
set_property IOSTANDARD LVCMOS33 [get_ports user_led]

# SFP0 of the LiteX Acorn Baseboard Mini: GTP channel X0Y6 (quad 216).
set_property PACKAGE_PIN B6  [get_ports sfp_txp]
set_property PACKAGE_PIN A6  [get_ports sfp_txn]
set_property PACKAGE_PIN B10 [get_ports sfp_rxp]
set_property PACKAGE_PIN A10 [get_ports sfp_rxn]
