`timescale 1ns/1ps

module music_rom (
    input wire clka,
    input wire [14:0] addra,
    output reg [7:0] douta
);
    always @(posedge clka)
        douta <= addra[7:0];
endmodule

module tb_audio_cpu_mmio;
    reg clk = 0;
    reg reset = 1;
    wire [31:0] imemaddr;
    reg  [31:0] imemdataout = 0;
    wire imemclk;
    wire [31:0] dmemaddr;
    wire [31:0] mmio_dataout;
    wire [31:0] mmio_ready;
    wire [31:0] ddr_dataout;
    wire ddr_ready;
    wire ddr_sel = dmemaddr[31:27] == 5'b00010;
    wire [31:0] dmemdataout = ddr_sel ? ddr_dataout : mmio_dataout;
    wire dmemready = ddr_sel ? ddr_ready : mmio_ready;
    wire [31:0] dmemdatain;
    wire [2:0] dmemop;
    wire dmemwe;
    wire dmemvalid;
    wire [31:0] dbgdata;

    reg [31:0] imem [0:16383];
    reg [31:0] ram [0:16383];
    reg [31:0] ram_dataout = 0;
    integer index;
    integer sample_writes = 0;
    integer control_writes = 0;
    integer rate_writes = 0;
    integer failures = 0;
    reg [15:0] first_sample = 0;
    reg [15:0] second_sample = 0;
    reg [15:0] third_sample = 0;
    reg [15:0] fourth_sample = 0;
    reg test_done = 0;
    reg [31:0] test_error = 32'hffffffff;

    always #10 clk = ~clk;

    rv32ip cpu (
        .clock(clk), .reset(reset),
        .imemaddr(imemaddr), .imemdataout(imemdataout),
        .imemready(1'b1), .imemclk(imemclk),
        .dmemaddr(dmemaddr), .dmemdataout(dmemdataout),
        .dmemdatain(dmemdatain), .dmemrdclk(), .dmemwrclk(),
        .dmemop(dmemop), .dmemwe(dmemwe), .dmemvalid(dmemvalid),
        .dmemready(dmemready), .dbgdata(dbgdata)
    );

    always @(posedge clk)
        imemdataout <= imem[imemaddr[15:2]];

    wire [31:0] awaddr;
    wire [2:0] awprot;
    wire [2:0] awsize;
    wire awvalid;
    wire awready;
    wire [31:0] wdata;
    wire [3:0] wstrb;
    wire wvalid;
    wire wready;
    wire [1:0] bresp;
    wire bvalid;
    wire bready;
    wire [31:0] araddr;
    wire [2:0] arprot;
    wire [2:0] arsize;
    wire arvalid;
    wire arready;
    wire [31:0] rdata;
    wire [1:0] rresp;
    wire rvalid;
    wire rready;

    axi4_lite_master master (
        .clk(clk), .rst_n(!reset),
        .req(dmemvalid), .req_write(dmemwe), .req_addr(dmemaddr),
        .req_wdata(dmemdatain), .req_op(dmemop),
        .req_ready(mmio_ready), .req_rdata(mmio_dataout),
        .m_axi_awaddr(awaddr), .m_axi_awprot(awprot),
        .m_axi_awsize(awsize), .m_axi_awvalid(awvalid),
        .m_axi_awready(awready), .m_axi_wdata(wdata),
        .m_axi_wstrb(wstrb), .m_axi_wvalid(wvalid),
        .m_axi_wready(wready), .m_axi_bresp(bresp),
        .m_axi_bvalid(bvalid), .m_axi_bready(bready),
        .m_axi_araddr(araddr), .m_axi_arprot(arprot),
        .m_axi_arsize(arsize), .m_axi_arvalid(arvalid),
        .m_axi_arready(arready), .m_axi_rdata(rdata),
        .m_axi_rresp(rresp), .m_axi_rvalid(rvalid),
        .m_axi_rready(rready)
    );

    wire mem_read;
    wire mem_write;
    wire [31:0] mem_addr;
    wire [31:0] mem_wdata;
    wire [3:0] mem_wstrb;
    wire ram_sel = mem_addr[31:17] == 15'd8;
    wire audio_sel = mem_addr[31:12] == 20'h00600;
    wire audio_control_write = mem_write && audio_sel &&
                               mem_addr[3:0] == 0 && mem_wstrb == 4'hf;
    wire audio_rate_write = mem_write && audio_sel &&
                            mem_addr[3:0] == 4 && mem_wstrb == 4'hf;
    wire audio_sample_write = mem_write && audio_sel &&
                              mem_addr[3:0] == 8 && mem_wstrb == 4'hf;
    wire audio_playing;
    wire audio_sample_request;
    wire [31:0] audio_status;
    wire aud_pwm;
    wire aud_sd;
    wire [31:0] mem_rdata = ram_sel ? ram_dataout :
                            audio_sel ? audio_status : 32'b0;

    axi4_lite_slave slave (
        .clk(clk), .rst_n(!reset),
        .s_axi_awaddr(awaddr), .s_axi_awprot(awprot),
        .s_axi_awsize(awsize), .s_axi_awvalid(awvalid),
        .s_axi_awready(awready), .s_axi_wdata(wdata),
        .s_axi_wstrb(wstrb), .s_axi_wvalid(wvalid),
        .s_axi_wready(wready), .s_axi_bresp(bresp),
        .s_axi_bvalid(bvalid), .s_axi_bready(bready),
        .s_axi_araddr(araddr), .s_axi_arprot(arprot),
        .s_axi_arsize(arsize), .s_axi_arvalid(arvalid),
        .s_axi_arready(arready), .s_axi_rdata(rdata),
        .s_axi_rresp(rresp), .s_axi_rvalid(rvalid),
        .s_axi_rready(rready), .mem_read(mem_read),
        .mem_write(mem_write), .mem_addr(mem_addr),
        .mem_wdata(mem_wdata), .mem_wstrb(mem_wstrb),
        .mem_rdata(mem_rdata)
    );

    // Model the board's CPU -> D-Cache -> AXI-Lite DDR read path.  The
    // external WAV is linked at 0x11000000; the rest remains in on-chip BRAM.
    wire [31:0] dawaddr;
    wire [2:0] dawprot;
    wire [2:0] dawsize;
    wire dawvalid;
    wire dawready;
    wire [31:0] dwdata;
    wire [3:0] dwstrb;
    wire dwvalid;
    wire dwready;
    wire [1:0] dbresp;
    wire dbvalid;
    wire dbready;
    wire [31:0] daraddr;
    wire [2:0] darprot;
    wire [2:0] darsize;
    wire darvalid;
    wire darready;
    wire [31:0] drdata;
    wire [1:0] drresp;
    wire drvalid;
    wire drready;
    wire [15:0] ddr_hit_count;
    wire [15:0] ddr_miss_count;
    wire ddr_mem_read;
    wire ddr_mem_write;
    wire [31:0] ddr_mem_addr;
    wire [31:0] ddr_mem_wdata;
    wire [3:0] ddr_mem_wstrb;
    reg [31:0] ddr_memory [0:4095];
    reg [31:0] ddr_read_latch = 0;

    dcache ddr_cache (
        .clk(clk), .rst_n(!reset), .invalidate(1'b0),
        .req(dmemvalid && ddr_sel), .req_write(dmemwe),
        .req_addr(dmemaddr), .req_wdata(dmemdatain), .req_op(dmemop),
        .req_ready(ddr_ready), .req_rdata(ddr_dataout),
        .m_axi_awaddr(dawaddr), .m_axi_awprot(dawprot),
        .m_axi_awsize(dawsize), .m_axi_awvalid(dawvalid),
        .m_axi_awready(dawready), .m_axi_wdata(dwdata),
        .m_axi_wstrb(dwstrb), .m_axi_wvalid(dwvalid),
        .m_axi_wready(dwready), .m_axi_bresp(dbresp),
        .m_axi_bvalid(dbvalid), .m_axi_bready(dbready),
        .m_axi_araddr(daraddr), .m_axi_arprot(darprot),
        .m_axi_arsize(darsize), .m_axi_arvalid(darvalid),
        .m_axi_arready(darready), .m_axi_rdata(drdata),
        .m_axi_rresp(drresp), .m_axi_rvalid(drvalid),
        .m_axi_rready(drready),
        .hit_count(ddr_hit_count), .miss_count(ddr_miss_count)
    );

    axi4_lite_slave ddr_slave (
        .clk(clk), .rst_n(!reset),
        .s_axi_awaddr(dawaddr), .s_axi_awprot(dawprot),
        .s_axi_awsize(dawsize), .s_axi_awvalid(dawvalid),
        .s_axi_awready(dawready), .s_axi_wdata(dwdata),
        .s_axi_wstrb(dwstrb), .s_axi_wvalid(dwvalid),
        .s_axi_wready(dwready), .s_axi_bresp(dbresp),
        .s_axi_bvalid(dbvalid), .s_axi_bready(dbready),
        .s_axi_araddr(daraddr), .s_axi_arprot(darprot),
        .s_axi_arsize(darsize), .s_axi_arvalid(darvalid),
        .s_axi_arready(darready), .s_axi_rdata(drdata),
        .s_axi_rresp(drresp), .s_axi_rvalid(drvalid),
        .s_axi_rready(drready), .mem_read(ddr_mem_read),
        .mem_write(ddr_mem_write), .mem_addr(ddr_mem_addr),
        .mem_wdata(ddr_mem_wdata), .mem_wstrb(ddr_mem_wstrb),
        .mem_rdata(ddr_read_latch)
    );

    always @(posedge clk) begin
        if (ddr_mem_read)
            ddr_read_latch <= ddr_memory[ddr_mem_addr[13:2]];
        if (ddr_mem_write) begin
            if (ddr_mem_wstrb[0]) ddr_memory[ddr_mem_addr[13:2]][7:0] <= ddr_mem_wdata[7:0];
            if (ddr_mem_wstrb[1]) ddr_memory[ddr_mem_addr[13:2]][15:8] <= ddr_mem_wdata[15:8];
            if (ddr_mem_wstrb[2]) ddr_memory[ddr_mem_addr[13:2]][23:16] <= ddr_mem_wdata[23:16];
            if (ddr_mem_wstrb[3]) ddr_memory[ddr_mem_addr[13:2]][31:24] <= ddr_mem_wdata[31:24];
        end
    end

    music_player audio (
        .clk(clk), .rst_n(!reset),
        .control_write(audio_control_write), .control_data(mem_wdata),
        .rate_write(audio_rate_write), .rate_data(mem_wdata),
        .sample_write(audio_sample_write), .sample_data(mem_wdata[15:0]),
        .playing(audio_playing), .sample_request(audio_sample_request),
        .status(audio_status), .AUD_PWM(aud_pwm), .AUD_SD(aud_sd)
    );

    task check;
        input condition;
        input [8*100-1:0] message;
        begin
            if (!condition) begin
                failures = failures + 1;
                $display("FAIL: %0s", message);
            end
        end
    endtask

    always @(negedge clk) begin
        if (((cpu.EX_PC >= 32'h490 && cpu.EX_PC <= 32'h4b0) ||
             (cpu.EX_PC >= 32'h534 && cpu.EX_PC <= 32'h590)) &&
            (cpu.EX_MemWr || cpu.EX_MemtoReg || cpu.mem_stall || cpu.EX_IsDiv))
            $display("TRACE pc=%h ID=%h EXpc=%h EXrs2=%h fwd=%h MEMwr=%b MEMload=%b addr=%h data=%h ready=%b stall=%b flush=%b div=%b done=%b",
                     cpu.pc, cpu.ID_Instr, cpu.EX_PC, cpu.EX_RS2Data,
                     cpu.EX_RS2DataFwd, cpu.MEM_MemWr, cpu.MEM_MemtoReg,
                     dmemaddr, dmemdatain, dmemready, cpu.mem_stall,
                     cpu.flushEX, cpu.EX_IsDiv, cpu.div_done);
    end

    always @(posedge clk) begin
        if (dmemvalid && dmemwe && dmemaddr[31:12] == 20'h00600)
            $display("CPU request: address=%h data=%h ready=%b MEM_data=%h MEM_op=%b pc=%h IDpc=%h ID=%h EXpc=%h EXwr=%b EXrs2=%h",
                     dmemaddr, dmemdatain, dmemready, cpu.MEM_RS2Data,
                     cpu.MEM_MemOp, cpu.pc, cpu.ID_PC, cpu.ID_Instr,
                     cpu.EX_PC, cpu.EX_MemWr, cpu.EX_RS2Data);
        if (master.state == 0 && dmemvalid && dmemwe && dmemaddr[31:12] == 20'h00600)
            $display("AXI capture: address=%h data=%h", dmemaddr, dmemdatain);
        if (mem_write && audio_sel)
            $display("AXI commit: address=%h data=%h strb=%b",
                     mem_addr, mem_wdata, mem_wstrb);
        if (mem_read && ram_sel)
            ram_dataout <= ram[mem_addr[15:2]];
        if (mem_write && ram_sel) begin
            if (mem_wstrb[0]) ram[mem_addr[15:2]][7:0] <= mem_wdata[7:0];
            if (mem_wstrb[1]) ram[mem_addr[15:2]][15:8] <= mem_wdata[15:8];
            if (mem_wstrb[2]) ram[mem_addr[15:2]][23:16] <= mem_wdata[23:16];
            if (mem_wstrb[3]) ram[mem_addr[15:2]][31:24] <= mem_wdata[31:24];
        end
        if (audio_control_write) begin
            control_writes <= control_writes + 1;
            $display("CPU audio control: %h", mem_wdata);
        end
        if (audio_rate_write) begin
            rate_writes <= rate_writes + 1;
            check(mem_wdata == 1040, "48 kHz sample divider is incorrect");
        end
        if (audio_sample_write) begin
            if (sample_writes == 0) first_sample <= mem_wdata[15:0];
            if (sample_writes == 1) second_sample <= mem_wdata[15:0];
            if (sample_writes == 2) third_sample <= mem_wdata[15:0];
            if (sample_writes == 3) fourth_sample <= mem_wdata[15:0];
            sample_writes <= sample_writes + 1;
        end
        if (mem_write && mem_addr == 32'h0010ff04)
            test_error <= mem_wdata;
        if (mem_write && mem_addr == 32'h0010ff00 && mem_wdata == 1) begin
            test_done <= 1;
            #100;
            $display("CPU test error=%h; controls=%0d rates=%0d samples=%0d; audio status=%h",
                     test_error, control_writes, rate_writes, sample_writes,
                     audio_status);
            check(test_error == 0, "actual audio C code reported a status error");
            check(control_writes == 3, "WAV selection should write control 0, 6, then 5");
            check(rate_writes == 1, "WAV selection should write the sample rate once");
            check(sample_writes >= 240 && sample_writes <= 256,
                  "two music_audio_tick calls must submit two 128-sample bursts");
            check(first_sample == 16'h8000 && second_sample == 16'hffff &&
                  third_sample == 16'h0000 && fourth_sample == 16'h7fff,
                  "signed 16-bit PCM must convert to unsigned offset binary");
            check(audio.sample_fifo[0] == 16'h8000 &&
                  audio.sample_fifo[1] == 16'hffff,
                  "FIFO contents differ from CPU PCM writes");
            if (failures == 0)
                $display("PASS: real CPU, C refill, AXI MMIO and PCM FIFO integration");
            else
                $display("FAIL: %0d audio CPU integration checks", failures);
            $finish;
        end
    end

    initial begin
        $readmemh("audio_cpu_test_i.hex", imem);
        $readmemh("audio_cpu_test_d.hex", ram);
        $readmemh("audio_cpu_test_ddr.hex", ddr_memory);
        repeat (5) @(negedge clk);
        reset = 0;
        repeat (200000) @(posedge clk);
        $display("FAIL: audio CPU integration timeout; pc=%h done=%b samples=%0d status=%h",
                 dbgdata, test_done, sample_writes, audio_status);
        $finish;
    end
endmodule
