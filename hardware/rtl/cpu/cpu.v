module board_top(
    input clk,
    input btnc,
    input btnr,
    input mode,
    input [7:0] sw,
    output [15:0] led,
    output [7:0] an,
    output [6:0] seg,
    output dp
);
    wire cpu_clock;
    wire manual_clock;
    
    debounce #(
        .COUNT_MAX(1_000_000)
    ) btnc_debounce (
        .clk        (clk),
        .rst        (btnr),
        .button_in  (btnc),
        .button_out (manual_clock)
    );
    
    assign cpu_clock = mode ? clk : manual_clock;

    wire cpu_reset;
    assign cpu_reset = btnr;
    
    wire [31:0] imemaddr;
    wire [31:0] imemdataout;
    wire        imemclk;
    
    wire [31:0] dmemaddr;
    wire [31:0] dmemdataout;
    wire [31:0] dmemdatain;
    wire        dmemrdclk;
    wire        dmemwrclk;
    wire [2:0]  dmemop;
    wire        dmemwe;
    wire [31:0] dbgdata;
    
    assign led = dbgdata[15:0];
    
    rv32ip mycpu(
    .clock       (cpu_clock),
    .reset       (cpu_reset),
    .imemaddr    (imemaddr),
    .imemdataout (imemdataout),
    .imemready   (1'b1),
    .imemclk     (imemclk),
    .dmemaddr    (dmemaddr),
    .dmemdataout (dmemdataout),
    .dmemdatain  (dmemdatain),
    .dmemrdclk   (dmemrdclk),
    .dmemwrclk   (dmemwrclk),
    .dmemop      (dmemop),
    .dmemwe      (dmemwe),
    .dmemvalid   (),
    .dmemready   (1'b1),
    .dbgdata     (dbgdata)
);

    wire io_sel;
    wire ram_sel;
    wire [31:0] ram_dataout;

    assign io_sel  = (dmemaddr == 32'h1000_0000);
    assign ram_sel = ~io_sel;
    dmem my_dmem(
        .addr    (dmemaddr),
        .dataout (ram_dataout),
        .datain  (dmemdatain),
        .rdclk   (dmemrdclk),
        .wrclk   (dmemwrclk),
        .memop   (dmemop),
        .we      (dmemwe && ram_sel),
        .debug_sel  (1'b0),
        .debug_we   (1'b0),
        .debug_addr (32'b0),
        .debug_data (32'b0)
    );
    assign dmemdataout = io_sel ? {24'b0, sw} : ram_dataout;

    imem my_imem(
        .clka  (1'b0),
        .wea   (1'b0),
        .addra (16'b0),
        .dina  (32'b0),
        .clkb  (imemclk),
        .enb   (1'b1),
        .addrb (imemaddr[17:2]),
        .doutb (imemdataout)
    );

    wire [31:0] result;

    assign result = mycpu.myregfile.regs[11];

    display my_display(
        .clk  (clk),
        .rst  (btnr),
        .data (result),
        .an   (an),
        .seg  (seg),
        .dp   (dp)
    );
endmodule

module rv32ip(
    input         clock,
    input         reset,
    output [31:0] imemaddr,
    input  [31:0] imemdataout,
    input         imemready,
    output        imemclk,
    output [31:0] dmemaddr,
    input  [31:0] dmemdataout,
    output [31:0] dmemdatain,
    output        dmemrdclk,
    output        dmemwrclk,
    output [2:0]  dmemop,
    output        dmemwe,
    output        dmemvalid,
    input         dmemready,
    output [31:0] dbgdata
);
    reg  [31:0] pc;
    wire [31:0] nextpc;

    reg  [31:0] ID_PC;
    reg  [31:0] ID_Instr;

    wire [31:0] instr;
    wire [6:0]  op;
    wire [2:0]  funct3;
    wire [6:0]  funct7;
    wire [4:0]  rs1;
    wire [4:0]  rs2;
    wire [4:0]  rd;
    wire [31:0] rs1_data;
    wire [31:0] rs2_data;
    wire [31:0] imm;
    wire        reg_we;
    wire [1:0]  alu_a_sel;
    wire [1:0]  alu_b_sel;
    wire [3:0]  alu_ctr;
    wire [2:0]  imm_sel;
    wire        mem_to_reg;
    wire        id_dmemwe;
    wire        is_jal;
    wire        is_jalr;
    wire        is_mul;
    wire        is_div;

    reg  [31:0] EX_PC;
    reg  [31:0] EX_Imm;
    reg  [31:0] EX_RS1Data;
    reg  [31:0] EX_RS2Data;
    reg  [4:0]  EX_RS1;
    reg  [4:0]  EX_RS2;
    reg  [4:0]  EX_Rd;
    reg  [1:0]  EX_ALUASel;
    reg  [1:0]  EX_ALUBSel;
    reg  [3:0]  EX_ALUCtr;
    reg         EX_IsJAL;
    reg         EX_IsJALR;
    reg         EX_IsMul;
    reg         EX_IsDiv;
    reg         EX_IsBranch;
    reg  [2:0]  EX_Funct3;
    reg         EX_RegWr;
    reg         EX_MemtoReg;
    reg         EX_MemWr;
    reg  [2:0]  EX_MemOp;

    wire [31:0] EX_RS1DataFwd;
    wire [31:0] EX_RS2DataFwd;
    wire [1:0]  ForwardA;
    wire [1:0]  ForwardB;
    wire [31:0] alu_a;
    wire [31:0] alu_b;
    wire [31:0] alu_result;
    wire [31:0] mul_result;
    wire [31:0] div_result;
    wire [31:0] ex_result;
    wire        div_busy;
    wire        div_done;
    wire        div_start;
    wire        less;
    wire        zero;
    reg         EX_BranchCond;
    wire [31:0] EX_BranchTarget;
    wire        EX_PCSrc;

    reg  [31:0] MEM_ALUResult;
    reg  [31:0] MEM_RS2Data;
    reg  [4:0]  MEM_Rd;
    reg         MEM_RegWr;
    reg         MEM_MemtoReg;
    reg         MEM_MemWr;
    reg  [2:0]  MEM_MemOp;

    reg  [31:0] WB_ALUResult;
    reg  [31:0] WB_MEMOut;
    reg  [4:0]  WB_Rd;
    reg         WB_RegWr;
    reg         WB_MemtoReg;
    wire [31:0] WB_RegWData;

    wire stallIF;
    wire stallID;
    wire stallEX;
    wire flushIF;
    wire flushID;
    wire flushEX;
    wire load_use;
    wire div_stall;
    wire mem_stall;
    wire if_stall;

    assign load_use = MEM_RegWr && MEM_MemtoReg &&
                    (MEM_Rd != 5'b0) &&
                    ((MEM_Rd == EX_RS1) || (MEM_Rd == EX_RS2));

    // A division holds IF/ID/EX and inserts bubbles into MEM until done.
    // This prevents duplicate writeback without introducing a gated clock.
    assign div_stall = EX_IsDiv && !div_done;
    assign mem_stall = dmemvalid && !dmemready;
    assign if_stall = !imemready;
    assign stallIF = load_use || div_stall || mem_stall || if_stall;
    assign stallID = load_use || div_stall || mem_stall || if_stall;
    assign stallEX = load_use || div_stall || mem_stall || if_stall;
    // While fetch waits, hold IF/ID/EX and insert a bubble into MEM.  This
    // prevents the current EX instruction from being written back repeatedly.
    // A pending branch stays in EX and redirects PC only after fetch is ready.
    assign flushEX = load_use || div_stall || if_stall;

    assign flushIF = EX_PCSrc && !stallID;
    assign flushID = EX_PCSrc && !stallEX;

    assign imemaddr = reset ? 32'b0 : pc;
    assign imemclk  = clock;
    assign dbgdata  = pc;

    assign nextpc = stallIF  ? pc :
                    EX_PCSrc ? EX_BranchTarget :
                               pc + 32'd4;

    always @(negedge clock or posedge reset) begin
        if (reset)
            pc <= 32'b0;
        else
            pc <= nextpc;
    end

    always @(negedge clock or posedge reset) begin
        if (reset) begin
            ID_PC    <= 32'b0;
            ID_Instr <= 32'b0;
        end
        else if (!stallID) begin
            if (flushIF) begin
                ID_PC    <= 32'b0;
                ID_Instr <= 32'b0;
            end
            else begin
                ID_PC    <= pc;
                ID_Instr <= imemdataout;
            end
        end
    end

    assign instr  = ID_Instr;
    assign op     = instr[6:0];
    assign funct3 = instr[14:12];
    assign funct7 = instr[31:25];
    assign rs1    = instr[19:15];
    assign rs2    = instr[24:20];
    assign rd     = instr[11:7];

    // ID �׶Σ������������׶�����Ŀ����ź�
    controller my_controller(
        .op         (op),
        .funct3     (funct3),
        .funct7     (funct7),
        .reg_we     (reg_we),
        .alu_a_sel  (alu_a_sel),
        .alu_b_sel  (alu_b_sel),
        .alu_ctr    (alu_ctr),
        .imm_sel    (imm_sel),
        .mem_to_reg (mem_to_reg),
        .dmemwe     (id_dmemwe),
        .is_jal     (is_jal),
        .is_jalr    (is_jalr),
        .is_mul     (is_mul),
        .is_div     (is_div)
    );

    // ID �׶Σ�����ָ����������������
    immgen my_immgen(
        .instr   (instr),
        .imm_sel (imm_sel),
        .imm     (imm)
    );

    // ID/EX �μĴ���������ʱ���֣���ˢʱ���ȫ�������ź�
    always @(negedge clock or posedge reset) begin
        if (reset) begin
            EX_PC       <= 32'b0;
            EX_Imm      <= 32'b0;
            EX_RS1Data  <= 32'b0;
            EX_RS2Data  <= 32'b0;
            EX_RS1      <= 5'b0;
            EX_RS2      <= 5'b0;
            EX_Rd       <= 5'b0;
            EX_ALUASel  <= 2'b0;
            EX_ALUBSel  <= 2'b0;
            EX_ALUCtr   <= 4'b0;
            EX_IsJAL    <= 1'b0;
            EX_IsJALR   <= 1'b0;
            EX_IsMul    <= 1'b0;
            EX_IsDiv    <= 1'b0;
            EX_IsBranch <= 1'b0;
            EX_Funct3   <= 3'b0;
            EX_RegWr    <= 1'b0;
            EX_MemtoReg <= 1'b0;
            EX_MemWr    <= 1'b0;
            EX_MemOp    <= 3'b0;
        end
        else if (!stallEX) begin
            if (flushID) begin
                EX_PC       <= 32'b0;
                EX_Imm      <= 32'b0;
                EX_RS1Data  <= 32'b0;
                EX_RS2Data  <= 32'b0;
                EX_RS1      <= 5'b0;
                EX_RS2      <= 5'b0;
                EX_Rd       <= 5'b0;
                EX_ALUASel  <= 2'b0;
                EX_ALUBSel  <= 2'b0;
                EX_ALUCtr   <= 4'b0;
                EX_IsJAL    <= 1'b0;
                EX_IsJALR   <= 1'b0;
                EX_IsMul    <= 1'b0;
                EX_IsDiv    <= 1'b0;
                EX_IsBranch <= 1'b0;
                EX_Funct3   <= 3'b0;
                EX_RegWr    <= 1'b0;
                EX_MemtoReg <= 1'b0;
                EX_MemWr    <= 1'b0;
                EX_MemOp    <= 3'b0;
            end
            else begin
                EX_PC       <= ID_PC;
                EX_Imm      <= imm;
                EX_RS1Data  <= rs1_data;
                EX_RS2Data  <= rs2_data;
                EX_RS1      <= rs1;
                EX_RS2      <= rs2;
                EX_Rd       <= rd;
                EX_ALUASel  <= alu_a_sel;
                EX_ALUBSel  <= alu_b_sel;
                EX_ALUCtr   <= alu_ctr;
                EX_IsJAL    <= is_jal;
                EX_IsJALR   <= is_jalr;
                EX_IsMul    <= is_mul;
                EX_IsDiv    <= is_div;
                EX_IsBranch <= (op == 7'b1100011);
                EX_Funct3   <= funct3;
                EX_RegWr    <= reg_we;
                EX_MemtoReg <= mem_to_reg;
                EX_MemWr    <= id_dmemwe;
                EX_MemOp    <= funct3;
            end
        end
        else begin
            EX_RS1Data <= EX_RS1DataFwd;
            EX_RS2Data <= EX_RS2DataFwd;
        end
    end

    // EX �׶Σ��ж�Դ�Ĵ����Ƿ���Ҫ�� MEM �� WB ǰת��00��ǰת��01��WBǰת��10��MEMǰת
    assign ForwardA =
        (MEM_RegWr && !MEM_MemtoReg &&
        MEM_Rd != 5'b0 && MEM_Rd == EX_RS1) ? 2'b10 :
        (WB_RegWr && WB_Rd != 5'b0 && WB_Rd == EX_RS1) ? 2'b01 :
        2'b00;

    assign ForwardB =
        (MEM_RegWr && !MEM_MemtoReg &&
        MEM_Rd != 5'b0 && MEM_Rd == EX_RS2) ? 2'b10 :
        (WB_RegWr && WB_Rd != 5'b0 && WB_Rd == EX_RS2) ? 2'b01 :
        2'b00;

    // EX �׶Σ�ѡ��ǰת���ݣ�MEM �е��½�������� WB
    assign EX_RS1DataFwd =
        (ForwardA == 2'b10) ? MEM_ALUResult :
        (ForwardA == 2'b01) ? WB_RegWData :
                            EX_RS1Data;

    assign EX_RS2DataFwd =
        (ForwardB == 2'b10) ? MEM_ALUResult :
        (ForwardB == 2'b01) ? WB_RegWData :
                            EX_RS2Data;

    // EX �׶Σ�ѡ�� ALU ���벢�������
    assign alu_a = (EX_ALUASel == 2'b01) ? EX_PC : EX_RS1DataFwd;
    assign alu_b = (EX_ALUBSel == 2'b01) ? EX_Imm :
                   (EX_ALUBSel == 2'b10) ? 32'd4 : EX_RS2DataFwd;

    alu my_alu(
        .dataa     (alu_a),
        .datab     (alu_b),
        .ALUctr    (EX_ALUCtr),
        .less      (less),
        .zero      (zero),
        .aluresult (alu_result)
    );

    mul32 my_mul32(
        .dataa  (EX_RS1DataFwd),
        .datab  (EX_RS2DataFwd),
        .funct3 (EX_Funct3),
        .result (mul_result)
    );

    // A preceding load first inserts the normal load-use bubble.  Start only
    // after its value reaches WB and is visible through the forwarding mux.
    assign div_start = EX_IsDiv && !div_busy && !div_done &&
                       !load_use && !mem_stall && !if_stall;

    div32 my_div32(
        .clock  (clock),
        .reset  (reset),
        .start  (div_start),
        .funct3 (EX_Funct3),
        .dataa  (EX_RS1DataFwd),
        .datab  (EX_RS2DataFwd),
        .busy   (div_busy),
        .done   (div_done),
        .result (div_result)
    );

    assign ex_result = EX_IsMul ? mul_result :
                       EX_IsDiv ? div_result : alu_result;

    // EX �׶Σ����� funct3 �� ALU ��־�ж�������֧�Ƿ����
    always @(*) begin
        EX_BranchCond = 1'b0;
        if (EX_IsBranch) begin
            case (EX_Funct3)
                3'b000: EX_BranchCond = zero;
                3'b001: EX_BranchCond = ~zero;
                3'b100: EX_BranchCond = less;
                3'b101: EX_BranchCond = ~less;
                3'b110: EX_BranchCond = less;
                3'b111: EX_BranchCond = ~less;
                default: EX_BranchCond = 1'b0;
            endcase
        end
    end

    // EX �׶Σ�JAL ��������֧ʹ�� PC+imm��JALR ʹ�� rs1+imm
    assign EX_BranchTarget = EX_IsJALR ?
        ((EX_RS1DataFwd + EX_Imm) & 32'hffff_fffe) :
        EX_PC + EX_Imm;

    // EX �׶Σ�ͳһ������ת�����ź�
    assign EX_PCSrc = EX_IsJAL | EX_IsJALR | EX_BranchCond;

    // EX/MEM �μĴ��������ݷô��ַ��Store ���ݺͺ��������ź�
    always @(negedge clock or posedge reset) begin
        if (reset) begin
            MEM_ALUResult <= 32'b0;
            MEM_RS2Data   <= 32'b0;
            MEM_Rd        <= 5'b0;
            MEM_RegWr     <= 1'b0;
            MEM_MemtoReg  <= 1'b0;
            MEM_MemWr     <= 1'b0;
            MEM_MemOp     <= 3'b0;
        end
        else if (!mem_stall) begin
            if (flushEX) begin
                MEM_ALUResult <= 32'b0;
                MEM_RS2Data   <= 32'b0;
                MEM_Rd        <= 5'b0;
                MEM_RegWr     <= 1'b0;
                MEM_MemtoReg  <= 1'b0;
                MEM_MemWr     <= 1'b0;
                MEM_MemOp     <= 3'b0;
            end
            else begin
                MEM_ALUResult <= ex_result;
                MEM_RS2Data   <= EX_RS2DataFwd;
                MEM_Rd        <= EX_Rd;
                MEM_RegWr     <= EX_RegWr;
                MEM_MemtoReg  <= EX_MemtoReg;
                MEM_MemWr     <= EX_MemWr;
                MEM_MemOp     <= EX_MemOp;
            end
        end
    end

    assign dmemaddr   = MEM_ALUResult;
    assign dmemdatain = MEM_RS2Data;
    assign dmemrdclk  = clock;
    assign dmemwrclk  = ~clock;
    assign dmemop     = MEM_MemOp;
    assign dmemwe     = MEM_MemWr;
    assign dmemvalid  = MEM_MemtoReg || MEM_MemWr;

    always @(negedge clock or posedge reset) begin
        if (reset) begin
            WB_ALUResult <= 32'b0;
            WB_MEMOut    <= 32'b0;
            WB_Rd        <= 5'b0;
            WB_RegWr     <= 1'b0;
            WB_MemtoReg  <= 1'b0;
        end
        else if (!mem_stall) begin
            WB_ALUResult <= MEM_ALUResult;
            WB_MEMOut    <= dmemdataout;
            WB_Rd        <= MEM_Rd;
            WB_RegWr     <= MEM_RegWr;
            WB_MemtoReg  <= MEM_MemtoReg;
        end
    end

    assign WB_RegWData = WB_MemtoReg ? WB_MEMOut : WB_ALUResult;

    regfile myregfile(
        .clock  (clock),
        .we     (WB_RegWr),
        .raddr1 (rs1),
        .raddr2 (rs2),
        .waddr  (WB_Rd),
        .wdata  (WB_RegWData),
        .rdata1 (rs1_data),
        .rdata2 (rs2_data)
    );
endmodule

// RV32M multiplication.  The high signed halves are obtained by correcting
// the unsigned product modulo 2^32, so all four instructions share one
// 32x32 multiplier datapath (implemented by Vivado with DSP resources).
module mul32(
    input  [31:0] dataa,
    input  [31:0] datab,
    input  [2:0]  funct3,
    output reg [31:0] result
);
    wire [63:0] unsigned_product;
    wire [31:0] signed_a_correction;
    wire [31:0] signed_b_correction;

    assign unsigned_product = dataa * datab;
    assign signed_a_correction = dataa[31] ? datab : 32'b0;
    assign signed_b_correction = datab[31] ? dataa : 32'b0;

    always @(*) begin
        case (funct3)
            3'b000: result = unsigned_product[31:0];
            3'b001: result = unsigned_product[63:32] -
                             signed_a_correction - signed_b_correction;
            3'b010: result = unsigned_product[63:32] -
                             signed_a_correction;
            3'b011: result = unsigned_product[63:32];
            default: result = 32'b0;
        endcase
    end
endmodule

// Iterative restoring divider.  Signed operations use magnitudes and apply
// the quotient/remainder signs after 32 unsigned divide iterations.
module div32(
    input         clock,
    input         reset,
    input         start,
    input  [2:0]  funct3,
    input  [31:0] dataa,
    input  [31:0] datab,
    output reg    busy,
    output reg    done,
    output reg [31:0] result
);
    reg [31:0] divisor;
    reg [31:0] quotient;
    reg [32:0] remainder;
    reg [5:0]  count;
    reg [2:0]  operation;
    reg        quotient_negative;
    reg        remainder_negative;

    wire [32:0] shifted_remainder;
    wire        subtract_divisor;
    wire [32:0] next_remainder;
    wire [31:0] next_quotient;

    assign shifted_remainder = {remainder[31:0], quotient[31]};
    assign subtract_divisor = shifted_remainder >= {1'b0, divisor};
    assign next_remainder = subtract_divisor ?
                            shifted_remainder - {1'b0, divisor} :
                            shifted_remainder;
    assign next_quotient = {quotient[30:0], subtract_divisor};

    always @(negedge clock or posedge reset) begin
        if (reset) begin
            busy               <= 1'b0;
            done               <= 1'b0;
            result             <= 32'b0;
            divisor            <= 32'b0;
            quotient           <= 32'b0;
            remainder          <= 33'b0;
            count              <= 6'b0;
            operation          <= 3'b0;
            quotient_negative  <= 1'b0;
            remainder_negative <= 1'b0;
        end
        else begin
            done <= 1'b0;

            if (start && !busy) begin
                operation <= funct3;

                if (datab == 32'b0) begin
                    // RISC-V: division by zero returns all ones for the
                    // quotient and the original dividend for the remainder.
                    busy   <= 1'b0;
                    done   <= 1'b1;
                    result <= funct3[1] ? dataa : 32'hffff_ffff;
                end
                else begin
                    busy      <= 1'b1;
                    count     <= 6'b0;
                    remainder <= 33'b0;

                    quotient <= (!funct3[0] && dataa[31]) ?
                                (32'b0 - dataa) : dataa;
                    divisor <= (!funct3[0] && datab[31]) ?
                               (32'b0 - datab) : datab;
                    quotient_negative <= !funct3[0] &&
                                         (dataa[31] ^ datab[31]);
                    remainder_negative <= !funct3[0] && dataa[31];
                end
            end
            else if (busy) begin
                quotient  <= next_quotient;
                remainder <= next_remainder;

                if (count == 6'd31) begin
                    busy <= 1'b0;
                    done <= 1'b1;

                    case (operation)
                        3'b100: result <= quotient_negative ?
                                          (32'b0 - next_quotient) :
                                          next_quotient;
                        3'b101: result <= next_quotient;
                        3'b110: result <= remainder_negative ?
                                          (32'b0 - next_remainder[31:0]) :
                                          next_remainder[31:0];
                        default: result <= next_remainder[31:0];
                    endcase
                end
                else begin
                    count <= count + 1'b1;
                end
            end
        end
    end
endmodule

module alu( input [31:0] dataa,
			input [31:0] datab,
			input [3:0] ALUctr,
			output less,
            output zero,
            output reg [31:0] aluresult
);

            wire [31:0] add_F;
            wire        add_cf;
            wire        add_of;  
            wire        add_zero;
            reg         addsub;
              
adder adder_in_alu(
    .A(dataa),
    .B(datab),
    .addsub(addsub),
    .F(add_F),
    .cf(add_cf),
    .zero(add_zero),
    .of(add_of)
);

    assign zero = add_zero;
    assign less = ALUctr[3] ? add_cf : (add_F[31] ^ add_of);

    always @ (*) begin
        addsub = 1'b0;
        aluresult = 32'b0;

        casez(ALUctr)
            4'b0000: begin
                addsub = 1'b0;
                aluresult = add_F;
            end
            
            4'b1000: begin
                addsub = 1'b1;
                aluresult = add_F;
            end
            
            4'b?001: begin
                aluresult = dataa << datab[4:0];
            end
            
            4'b?010: begin
                addsub = 1'b1;
                aluresult = {31'b0, less};
            end

            4'b?011: begin
                aluresult = datab;
            end
            
            4'b?100: begin
                aluresult = dataa ^ datab;
            end
            
            4'b0101: begin
                aluresult = dataa >> datab[4:0];
            end
            
            4'b1101: begin
                aluresult = $signed(dataa) >>> datab[4:0];
            end

            4'b?110: begin
                aluresult = dataa | datab;
            end

            4'b?111: begin
                aluresult = dataa & datab;
            end

            default: begin
                addsub = 1'b0;
                aluresult = 32'b0;
            end
        endcase
    end
endmodule

module adder(
	input  [31:0] A,
	input  [31:0] B,
	input  addsub,
	output [31:0] F,
	output cf,
	output zero,
	output of
	);

    wire [31:0] B_xor;
    wire [32:0] result;

    assign B_xor = B ^ {32{addsub}};
    assign result = {1'b0, A} + {1'b0, B_xor} + {31'b0, addsub};
    assign F = result[31:0];
    assign cf = addsub ? ~result[32] : result[32];
    assign of = ~(A[31] ^ B_xor [31]) & (A[31] ^ F[31]);
    assign zero = ~|F;

endmodule

module immgen(
    input [31:0] instr,
    input [2:0]  imm_sel,
    output reg [31:0] imm
);
    always @(*) begin
        case (imm_sel)
            3'b000:
                imm = {{20{instr[31]}}, instr[31:20]};

            3'b001:
                imm = {instr[31:12], 12'b0};

            3'b010:
                imm = {{20{instr[31]}}, instr[31:25], instr[11:7]};
            
            3'b011:
                imm = {{19{instr[31]}}, instr[31], instr[7],
                        instr[30:25], instr[11:8], 1'b0};

            3'b100:
                imm = {{11{instr[31]}}, instr[31], instr[19:12],
                        instr[20], instr[30:21], 1'b0};

            default:
                imm = 32'b0;
        endcase
    end
endmodule

 module regfile(
    input  clock,
    input  we,
    input  [4:0]  raddr1,
	input  [4:0]  raddr2,
	input  [4:0]  waddr,
	input  [31:0] wdata,
	output [31:0] rdata1,
	output [31:0] rdata2
	);
	
	//The regfile
	reg [31:0] regs[31:0];	
	
	//add your code here

    integer i;
	initial begin
		for (i = 0; i < 32; i = i + 1)
			regs[i] = 32'b0;
	end

	always @(posedge clock) begin
        if (we && waddr != 5'b0)
            regs[waddr] <= wdata;
	end

    assign rdata1 = (raddr1 == 5'b0) ? 32'b0 : regs[raddr1];
    assign rdata2 = (raddr2 == 5'b0) ? 32'b0 : regs[raddr2];
	
endmodule

module controller(
    input  [6:0] op,
    input  [2:0] funct3,
    input  [6:0] funct7,

    output reg       reg_we,
    output reg [1:0] alu_a_sel,
    output reg [1:0] alu_b_sel,
    output reg [3:0] alu_ctr,
    output reg [2:0] imm_sel,
    output reg       mem_to_reg,
    output reg       dmemwe,
    output reg       is_jal,
    output reg       is_jalr,
    output reg       is_mul,
    output reg       is_div
);
    always @(*) begin
        reg_we     = 1'b0;
        alu_a_sel  = 2'b00;
        alu_b_sel  = 2'b00;
        alu_ctr    = 4'b0000;
        imm_sel    = 3'b000;
        mem_to_reg = 1'b0;
        dmemwe     = 1'b0;
        is_jal     = 1'b0;
        is_jalr    = 1'b0;
        is_mul     = 1'b0;
        is_div     = 1'b0;

        case (op)
            7'b0110111: begin
                reg_we = 1'b1;
                imm_sel= 3'b001;
                alu_b_sel = 2'b01;
                alu_ctr = 4'b0011;
            end

            7'b0010111: begin
                reg_we    = 1'b1;
                imm_sel   = 3'b001;
                alu_a_sel = 2'b01;
                alu_b_sel = 2'b01;
                alu_ctr   = 4'b0000;
            end

            7'b0010011: begin
                reg_we = 1'b1;
                imm_sel= 3'b000;
                alu_a_sel = 2'b00;
                alu_b_sel = 2'b01;
                case (funct3)
                    3'b000: alu_ctr = 4'b0000;
                    3'b010: alu_ctr = 4'b0010;
                    3'b011: alu_ctr = 4'b1010;
                    3'b100: alu_ctr = 4'b0100;
                    3'b110: alu_ctr = 4'b0110;
                    3'b111: alu_ctr = 4'b0111;
                    3'b001: alu_ctr = 4'b0001;
                    3'b101: begin
                        if (funct7[5])
                            alu_ctr = 4'b1101;
                        else
                            alu_ctr = 4'b0101;
                    end
                    default: alu_ctr = 4'b0000;
                endcase
            end

            7'b0110011: begin
                reg_we = 1'b1;
                alu_a_sel = 2'b00;
                alu_b_sel = 2'b00;

                if (funct7 == 7'b0000001) begin
                    // All eight RV32M operations share the normal writeback
                    // path; division holds EX until its iterative unit done.
                    if (funct3 <= 3'b011)
                        is_mul = 1'b1;
                    else
                        is_div = 1'b1;
                end
                else begin
                    case (funct3)
                        3'b000: begin
                            if (funct7[5])
                                alu_ctr = 4'b1000;
                            else
                                alu_ctr = 4'b0000;
                        end

                        3'b001: alu_ctr = 4'b0001;
                        3'b010: alu_ctr = 4'b0010;
                        3'b011: alu_ctr = 4'b1010;
                        3'b100: alu_ctr = 4'b0100;

                        3'b101: begin
                            if (funct7[5])
                                alu_ctr = 4'b1101;
                            else
                                alu_ctr = 4'b0101;
                        end

                        3'b110: alu_ctr = 4'b0110;
                        3'b111: alu_ctr = 4'b0111;

                        default: alu_ctr = 4'b0000;
                    endcase
                end
            end

            7'b1101111: begin
                reg_we    = 1'b1;
                imm_sel   = 3'b100;
                alu_a_sel = 2'b01;
                alu_b_sel = 2'b10;
                alu_ctr   = 4'b0000;
                is_jal    = 1'b1;
            end

            7'b1100111: begin
                reg_we    = 1'b1;
                imm_sel   = 3'b000;
                alu_a_sel = 2'b01;
                alu_b_sel = 2'b10;
                alu_ctr   = 4'b0000;
                is_jalr   = 1'b1;
            end

            7'b1100011: begin
                reg_we    = 1'b0;
                imm_sel   = 3'b011;
                alu_a_sel = 2'b00;
                alu_b_sel = 2'b00;

                case (funct3)
                    3'b110,
                    3'b111: alu_ctr = 4'b1010;
                    default: alu_ctr = 4'b0010;
                endcase
            end

            7'b0000011: begin
                reg_we     = 1'b1;
                imm_sel    = 3'b000;
                alu_a_sel  = 2'b00;
                alu_b_sel  = 2'b01;
                alu_ctr    = 4'b0000;
                mem_to_reg = 1'b1;
                dmemwe     = 1'b0;
            end

            7'b0100011: begin
                reg_we    = 1'b0;
                imm_sel   = 3'b010;
                alu_a_sel = 2'b00;
                alu_b_sel = 2'b01;
                alu_ctr   = 4'b0000;
                dmemwe    = 1'b1;
            end

            default: begin
                reg_we     = 1'b0;
                alu_a_sel  = 2'b00;
                alu_b_sel  = 2'b00;
                alu_ctr    = 4'b0000;
                imm_sel    = 3'b000;
                mem_to_reg = 1'b0;
                dmemwe     = 1'b0;
                is_jal     = 1'b0;
                is_jalr    = 1'b0;
            end
        endcase
    end


endmodule

module hex2seg (
    input      [3:0] hex,
    output reg [6:0] seg
);
    always @(*) begin
        case (hex)
            4'h0: seg = 7'b1000000;
            4'h1: seg = 7'b1111001;
            4'h2: seg = 7'b0100100;
            4'h3: seg = 7'b0110000;
            4'h4: seg = 7'b0011001;
            4'h5: seg = 7'b0010010;
            4'h6: seg = 7'b0000010;
            4'h7: seg = 7'b1111000;
            4'h8: seg = 7'b0000000;
            4'h9: seg = 7'b0010000;
            4'ha: seg = 7'b0001000;
            4'hb: seg = 7'b0000011;
            4'hc: seg = 7'b1000110;
            4'hd: seg = 7'b0100001;
            4'he: seg = 7'b0000110;
            4'hf: seg = 7'b0001110;
            default: seg = 7'b1111111;
        endcase
    end
endmodule

module dmem(
    input  [31:0] addr,
    output reg [31:0] dataout,
    input  [31:0] datain,
    input         rdclk,
    input         wrclk,
    input  [2:0]  memop,
    input         we,
    input         debug_sel,
    input         debug_we,
    input  [31:0] debug_addr,
    input  [31:0] debug_data
);

    reg  [3:0]  wea;
    reg  [31:0] ram_din;
    wire [31:0] ram_dout;

    reg  [7:0]  read_byte;
    reg  [15:0] read_half;

    always @(*) begin
        wea     = 4'b0000;
        ram_din = 32'b0;

        if (we) begin
            case (memop)
                3'b000: begin
                    ram_din = {4{datain[7:0]}};

                    case (addr[1:0])
                        2'b00: wea = 4'b0001;
                        2'b01: wea = 4'b0010;
                        2'b10: wea = 4'b0100;
                        2'b11: wea = 4'b1000;
                        default: wea = 4'b0000;
                    endcase
                end

                3'b001: begin
                    if (addr[1] == 1'b0) begin
                        wea     = 4'b0011;
                        ram_din = {16'b0, datain[15:0]};
                    end
                    else begin
                        wea     = 4'b1100;
                        ram_din = {datain[15:0], 16'b0};
                    end
                end

                3'b010: begin
                    wea     = 4'b1111;
                    ram_din = datain;
                end

                default: begin
                    wea     = 4'b0000;
                    ram_din = 32'b0;
                end
            endcase
        end
    end

    data_bram my_testmem (
        .addra (debug_sel ? debug_addr[16:2] : addr[16:2]),
        .clka  (wrclk),
        .dina  (debug_sel ? debug_data : ram_din),
        .ena   (debug_sel ? debug_we : we),
        .wea   (debug_sel ? {4{debug_we}} : wea),

        .addrb (addr[16:2]),
        .clkb  (rdclk),
        .doutb (ram_dout),
        .enb   (debug_sel ? 1'b0 : ~we)
    );

    always @(*) begin
        case (addr[1:0])
            2'b00: read_byte = ram_dout[7:0];
            2'b01: read_byte = ram_dout[15:8];
            2'b10: read_byte = ram_dout[23:16];
            2'b11: read_byte = ram_dout[31:24];
            default: read_byte = 8'b0;
        endcase
    end

    always @(*) begin
        if (addr[1] == 1'b0)
            read_half = ram_dout[15:0];
        else
            read_half = ram_dout[31:16];
    end

    always @(*) begin
        case (memop)
            3'b000: begin
                dataout = {{24{read_byte[7]}}, read_byte};
            end

            3'b001: begin
                dataout = {{16{read_half[15]}}, read_half};
            end

            3'b010: begin
                dataout = ram_dout;
            end

            3'b100: begin
                dataout = {24'b0, read_byte};
            end

            3'b101: begin
                dataout = {16'b0, read_half};
            end

            default: begin
                dataout = 32'b0;
            end
        endcase
    end

endmodule

module testdmem(
    addra,
    clka,
    dina,
    ena,
    wea,
    addrb,
    clkb,
    doutb,
    enb);

    input [14:0] addra;
    input clka;
    input [31:0] dina;
    input ena;
    input [3:0] wea;
    input [14:0] addrb;
    input clkb;
    input enb;
    output reg [31:0] doutb;

    reg [31:0] tempout;
    wire [31:0] tempin;

    reg [31:0] ram [32767:0];

    always@(posedge clkb)
    begin
        if(ena)
            tempout<=ram[addra];
        else
            if(enb) doutb <= ram[addrb];
    end

    assign tempin[7:0]   = (wea[0]) ? dina[7:0]   : tempout[7:0];
    assign tempin[15:8]  = (wea[1]) ? dina[15:8]  : tempout[15:8];
    assign tempin[23:16] = (wea[2]) ? dina[23:16] : tempout[23:16];
    assign tempin[31:24] = (wea[3]) ? dina[31:24] : tempout[31:24];

    always@(posedge clka)
    begin
        if(ena)
        begin
            ram[addra]<=tempin;
        end
    end

endmodule

module debounce #(
    parameter COUNT_MAX = 1_000_000
)(
    input  wire clk,
    input  wire rst,
    input  wire button_in,
    output reg  button_out
);

    reg button_sync_0;
    reg button_sync_1;

    always @(posedge clk) begin
        if (rst) begin
            button_sync_0 <= 1'b0;
            button_sync_1 <= 1'b0;
        end else begin
            button_sync_0 <= button_in;
            button_sync_1 <= button_sync_0;
        end
    end

    reg [31:0] count;

    always @(posedge clk) begin
        if (rst) begin
            count      <= 32'b0;
            button_out <= 1'b0;
        end else begin
            if (button_sync_1 == button_out) begin
                count <= 32'b0;
            end else begin
                if (count >= COUNT_MAX - 1) begin
                    count      <= 32'b0;
                    button_out <= button_sync_1;
                end else begin
                    count <= count + 1'b1;
                end
            end
        end
    end

endmodule

module display(
    input  wire        clk,
    input  wire        rst,
    input  wire [31:0] data,
    output reg  [7:0]  an,
    output wire [6:0]  seg,
    output wire        dp
);

    reg [15:0] scan_count;

    always @(posedge clk) begin
        if (rst)
            scan_count <= 16'b0;
        else
            scan_count <= scan_count + 1'b1;
    end

    wire [2:0] digit_sel;
    assign digit_sel = scan_count[15:13];

    reg [3:0] current_hex;

    always @(*) begin
        case (digit_sel)
            3'd0: begin
                an         = 8'b1111_1110;
                current_hex = data[3:0];
            end

            3'd1: begin
                an         = 8'b1111_1101;
                current_hex = data[7:4];
            end

            3'd2: begin
                an         = 8'b1111_1011;
                current_hex = data[11:8];
            end

            3'd3: begin
                an         = 8'b1111_0111;
                current_hex = data[15:12];
            end

            3'd4: begin
                an         = 8'b1110_1111;
                current_hex = data[19:16];
            end

            3'd5: begin
                an         = 8'b1101_1111;
                current_hex = data[23:20];
            end

            3'd6: begin
                an         = 8'b1011_1111;
                current_hex = data[27:24];
            end

            3'd7: begin
                an         = 8'b0111_1111;
                current_hex = data[31:28];
            end

            default: begin
                an         = 8'b1111_1111;
                current_hex = 4'b0;
            end
        endcase
    end

    hex2seg my_hex2seg(
        .hex(current_hex),
        .seg(seg)
    );

    assign dp = 1'b1;

endmodule