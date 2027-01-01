# Vivado build of the same design, for comparison:
#   vivado -mode batch -source vivado.tcl
read_verilog top.v
read_xdc top.xdc
synth_design -top top -part xc7a200tsbg484-3
opt_design
place_design
route_design
write_bitstream -force top.bit
