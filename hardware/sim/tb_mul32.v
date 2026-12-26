`timescale 1ns/1ps

module tb_mul32;
    reg  [31:0] dataa;
    reg  [31:0] datab;
    reg  [2:0]  funct3;
    wire [31:0] result;

    integer tests;
    integer errors;
    integer index;

    mul32 dut(
        .dataa  (dataa),
        .datab  (datab),
        .funct3 (funct3),
        .result (result)
    );

    task check;
        input [31:0] a;
        input [31:0] b;
        input [2:0]  operation;
        reg signed [63:0] expected_a;
        reg signed [63:0] expected_b;
        reg signed [63:0] expected_product;
        reg [31:0] expected;
        begin
            dataa = a;
            datab = b;
            funct3 = operation;

            case (operation)
                3'b000, 3'b001: begin
                    expected_a = {{32{a[31]}}, a};
                    expected_b = {{32{b[31]}}, b};
                end
                3'b010: begin
                    expected_a = {{32{a[31]}}, a};
                    expected_b = {32'b0, b};
                end
                default: begin
                    expected_a = {32'b0, a};
                    expected_b = {32'b0, b};
                end
            endcase

            expected_product = expected_a * expected_b;
            expected = (operation == 3'b000) ?
                       expected_product[31:0] : expected_product[63:32];
            #1;
            tests = tests + 1;

            if (result !== expected) begin
                errors = errors + 1;
                $display("FAIL op=%b a=%h b=%h got=%h expected=%h",
                         operation, a, b, result, expected);
            end
        end
    endtask

    task check_all;
        input [31:0] a;
        input [31:0] b;
        begin
            check(a, b, 3'b000);
            check(a, b, 3'b001);
            check(a, b, 3'b010);
            check(a, b, 3'b011);
        end
    endtask

    initial begin
        dataa = 0;
        datab = 0;
        funct3 = 0;
        tests = 0;
        errors = 0;

        check_all(32'h00000000, 32'h00000000);
        check_all(32'h00000000, 32'hffffffff);
        check_all(32'h00000001, 32'h00000001);
        check_all(32'h00000007, 32'h00000009);
        check_all(32'hffffffff, 32'h00000002);
        check_all(32'hffffffff, 32'hffffffff);
        check_all(32'h80000000, 32'h00000002);
        check_all(32'h80000000, 32'hffffffff);
        check_all(32'h80000000, 32'h80000000);
        check_all(32'h7fffffff, 32'h7fffffff);
        check_all(32'h7fffffff, 32'hffffffff);
        check_all(32'h12345678, 32'h9abcdef0);
        check_all(32'hdeadbeef, 32'hcafebabe);

        for (index = 0; index < 1000; index = index + 1)
            check_all($random, $random);

        if (errors == 0)
            $display("PASS: %0d RV32M multiplication checks", tests);
        else
            $display("FAIL: %0d errors in %0d checks", errors, tests);

        $finish;
    end
endmodule
