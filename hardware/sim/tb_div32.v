`timescale 1ns/1ps

module tb_div32;
    reg         clock;
    reg         reset;
    reg         start;
    reg  [2:0]  funct3;
    reg  [31:0] dataa;
    reg  [31:0] datab;
    wire        busy;
    wire        done;
    wire [31:0] result;

    integer tests;
    integer errors;
    integer index;

    div32 dut(
        .clock  (clock),
        .reset  (reset),
        .start  (start),
        .funct3 (funct3),
        .dataa  (dataa),
        .datab  (datab),
        .busy   (busy),
        .done   (done),
        .result (result)
    );

    always #5 clock = ~clock;

    task check;
        input [31:0] a;
        input [31:0] b;
        input [2:0]  operation;
        reg signed [31:0] signed_a;
        reg signed [31:0] signed_b;
        reg [31:0] expected;
        begin
            signed_a = a;
            signed_b = b;

            if (b == 0) begin
                expected = operation[1] ? a : 32'hffffffff;
            end
            else begin
                case (operation)
                    3'b100: begin
                        if (a == 32'h80000000 && b == 32'hffffffff)
                            expected = 32'h80000000;
                        else
                            expected = signed_a / signed_b;
                    end
                    3'b101: expected = a / b;
                    3'b110: begin
                        if (a == 32'h80000000 && b == 32'hffffffff)
                            expected = 0;
                        else
                            expected = signed_a % signed_b;
                    end
                    default: expected = a % b;
                endcase
            end

            @(negedge clock);
            dataa = a;
            datab = b;
            funct3 = operation;
            start = 1;
            @(negedge clock);
            #1;
            start = 0;

            while (!done) begin
                @(negedge clock);
                #1;
            end

            tests = tests + 1;
            if (result !== expected) begin
                errors = errors + 1;
                $display("FAIL op=%b a=%h b=%h got=%h expected=%h",
                         operation, a, b, result, expected);
            end

            @(negedge clock);
            #1;
        end
    endtask

    task check_all;
        input [31:0] a;
        input [31:0] b;
        begin
            check(a, b, 3'b100);
            check(a, b, 3'b101);
            check(a, b, 3'b110);
            check(a, b, 3'b111);
        end
    endtask

    initial begin
        clock = 0;
        reset = 1;
        start = 0;
        funct3 = 0;
        dataa = 0;
        datab = 0;
        tests = 0;
        errors = 0;

        repeat (3) @(negedge clock);
        #1 reset = 0;

        check_all(32'h00000000, 32'h00000000);
        check_all(32'h00000007, 32'h00000000);
        check_all(32'h00000007, 32'h00000002);
        check_all(32'hfffffff9, 32'h00000002);
        check_all(32'h00000007, 32'hfffffffe);
        check_all(32'hfffffff9, 32'hfffffffe);
        check_all(32'h80000000, 32'hffffffff);
        check_all(32'h80000000, 32'h00000002);
        check_all(32'h7fffffff, 32'h00000003);
        check_all(32'hffffffff, 32'hffffffff);
        check_all(32'h12345678, 32'h00001234);
        check_all(32'hdeadbeef, 32'hcafebabe);

        for (index = 0; index < 50; index = index + 1)
            check_all($random, $random);

        if (errors == 0)
            $display("PASS: %0d RV32M division checks", tests);
        else
            $display("FAIL: %0d errors in %0d checks", errors, tests);

        $finish;
    end
endmodule
