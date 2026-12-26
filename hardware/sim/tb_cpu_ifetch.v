`timescale 1ns/1ps

module tb_cpu_ifetch;
    reg clock = 1'b0;
    reg reset = 1'b1;
    wire [31:0] imemaddr;
    reg  [31:0] imemdataout = 32'b0;
    wire imemclk;
    wire imemready;
    wire [31:0] dmemaddr;
    wire [31:0] dmemdatain;
    wire [2:0] dmemop;
    wire dmemwe;
    wire dmemvalid;
    wire [31:0] dbgdata;

    reg [31:0] imem [0:31];
    reg [2:0] wait_cycles = 3'b0;
    reg delayed_branch = 1'b0;
    reg delayed_target = 1'b0;
    reg [31:0] stored_value = 32'b0;
    integer store_count = 0;
    integer x1_writes = 0;
    integer errors = 0;
    integer index;

    assign imemready = (wait_cycles == 0);

    always #10 clock = ~clock;

    rv32ip dut (
        .clock(clock), .reset(reset),
        .imemaddr(imemaddr), .imemdataout(imemdataout),
        .imemready(imemready), .imemclk(imemclk),
        .dmemaddr(dmemaddr), .dmemdataout(32'b0),
        .dmemdatain(dmemdatain), .dmemrdclk(), .dmemwrclk(),
        .dmemop(dmemop), .dmemwe(dmemwe), .dmemvalid(dmemvalid),
        .dmemready(1'b1), .dbgdata(dbgdata)
    );

    // Match the synchronous BRAM read used by the real CPU.
    always @(posedge clock)
        imemdataout <= imem[imemaddr[6:2]];

    // First delay at PC=0x14 coincides with the backward BNE in EX.  The second
    // delay at PC=0x1c is the target of JAL and checks target-side stalls.
    always @(negedge clock or posedge reset) begin
        if (reset) begin
            wait_cycles <= 0;
            delayed_branch <= 1'b0;
            delayed_target <= 1'b0;
        end else if (wait_cycles != 0) begin
            wait_cycles <= wait_cycles - 1'b1;
        end else if ((imemaddr == 32'h14) && !delayed_branch) begin
            wait_cycles <= 3'd5;
            delayed_branch <= 1'b1;
        end else if ((imemaddr == 32'h1c) && !delayed_target) begin
            wait_cycles <= 3'd4;
            delayed_target <= 1'b1;
        end
    end

    always @(negedge clock) begin
        if (!reset && dmemvalid && dmemwe && dmemaddr == 32'h20) begin
            stored_value <= dmemdatain;
            store_count <= store_count + 1;
        end
    end

    always @(posedge clock) begin
        if (!reset && dut.WB_RegWr && dut.WB_Rd == 5'd1)
            x1_writes <= x1_writes + 1;
    end

    task expect32;
        input [31:0] actual;
        input [31:0] expected;
        input integer test_id;
        begin
            if (actual !== expected) begin
                $display("FAIL test %0d: got %h, expected %h",
                         test_id, actual, expected);
                errors = errors + 1;
            end
        end
    endtask

    initial begin
        for (index = 0; index < 32; index = index + 1)
            imem[index] = 32'h00000013;

        imem[0] = 32'h00000093; // addi x1,x0,0
        imem[1] = 32'h00500113; // addi x2,x0,5
        imem[2] = 32'h00108093; // loop: addi x1,x1,1
        imem[3] = 32'hfff10113; // addi x2,x2,-1
        imem[4] = 32'hfe011ce3; // bne x2,x0,loop
        imem[5] = 32'h0080006f; // jal x0,+8
        imem[6] = 32'h06300093; // skipped: addi x1,x0,99
        imem[7] = 32'h00008193; // addi x3,x1,0
        imem[8] = 32'h02302023; // sw x3,32(x0)
        imem[9] = 32'h0000006f; // stop: jal x0,0

        repeat (5) @(negedge clock);
        reset = 1'b0;
        repeat (500) @(negedge clock);

        expect32(dut.myregfile.regs[1], 32'd5, 1);
        expect32(dut.myregfile.regs[2], 32'd0, 2);
        expect32(dut.myregfile.regs[3], 32'd5, 3);
        expect32(stored_value, 32'd5, 4);
        expect32(store_count, 32'd1, 5);
        expect32(x1_writes, 32'd6, 6);
        expect32({31'b0, delayed_branch}, 32'd1, 7);
        expect32({31'b0, delayed_target}, 32'd1, 8);
        // The stop JAL redirects in EX, so PC can be sampled at the branch,
        // its fall-through, or one further prefetch address.
        if (dbgdata != 32'h24 && dbgdata != 32'h28 && dbgdata != 32'h2c) begin
            $display("FAIL test 9: got %h, expected stop-loop PC 24/28/2c",
                     dbgdata);
            errors = errors + 1;
        end

        if (errors == 0)
            $display("PASS: 9 CPU instruction-stall, branch and writeback checks");
        else
            $display("FAIL: %0d CPU instruction-fetch checks", errors);
        $finish;
    end

    initial begin
        #100000;
        $display("FAIL: CPU instruction-fetch simulation timeout");
        $finish;
    end
endmodule
