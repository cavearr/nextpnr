set_property PACKAGE_PIN C18 [get_ports clk100]
set_property IOSTANDARD LVCMOS33 [get_ports clk100]
create_clock -period 10.000 -name clk100 [get_ports clk100]

set_property PACKAGE_PIN AB15 [get_ports user_led]
set_property IOSTANDARD LVCMOS33 [get_ports user_led]
