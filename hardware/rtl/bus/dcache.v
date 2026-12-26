// 1 KiB direct-mapped DDR data cache: 64 lines x 16 bytes.
// Write-through, no-write-allocate; a write invalidates its cached line.
module dcache (
    input  wire        clk,
    input  wire        rst_n,
    input  wire        invalidate,

    input  wire        req,
    input  wire        req_write,
    input  wire [31:0] req_addr,
    input  wire [31:0] req_wdata,
    input  wire [2:0]  req_op,
    output wire        req_ready,
    output wire [31:0] req_rdata,

    output wire [31:0] m_axi_awaddr,
    output wire [2:0]  m_axi_awprot,
    output wire [2:0]  m_axi_awsize,
    output wire        m_axi_awvalid,
    input  wire        m_axi_awready,
    output wire [31:0] m_axi_wdata,
    output wire [3:0]  m_axi_wstrb,
    output wire        m_axi_wvalid,
    input  wire        m_axi_wready,
    input  wire [1:0]  m_axi_bresp,
    input  wire        m_axi_bvalid,
    output wire        m_axi_bready,
    output wire [31:0] m_axi_araddr,
    output wire [2:0]  m_axi_arprot,
    output wire [2:0]  m_axi_arsize,
    output wire        m_axi_arvalid,
    input  wire        m_axi_arready,
    input  wire [31:0] m_axi_rdata,
    input  wire [1:0]  m_axi_rresp,
    input  wire        m_axi_rvalid,
    output wire        m_axi_rready,

    output reg  [15:0] hit_count,
    output reg  [15:0] miss_count
);
    localparam [3:0] STATE_IDLE        = 4'd0;
    localparam [3:0] STATE_REFILL_REQ  = 4'd1;
    localparam [3:0] STATE_REFILL_WAIT = 4'd2;
    localparam [3:0] STATE_READ_FINISH = 4'd3;
    localparam [3:0] STATE_WRITE_REQ   = 4'd4;
    localparam [3:0] STATE_WRITE_WAIT  = 4'd5;
    localparam [3:0] STATE_DONE        = 4'd6;

    reg [3:0]  state;
    reg [31:0] saved_addr;
    reg [31:0] saved_wdata;
    reg [2:0]  saved_op;
    reg [1:0]  refill_word;
    reg [31:0] read_result;

    reg [31:0] data_memory [0:255];
    reg [21:0] tag_memory [0:63];
    reg [63:0] valid;

    wire [5:0] line_index = saved_addr[9:4];
    wire [7:0] data_index = {saved_addr[9:4], saved_addr[3:2]};
    wire [31:0] cached_word = data_memory[data_index];
    wire cache_hit = valid[line_index] &&
                     (tag_memory[line_index] == saved_addr[31:10]);

    wire [31:0] shifted_read_data =
        cached_word >> {saved_addr[1:0], 3'b000};
    wire [7:0] selected_byte = shifted_read_data[7:0];
    wire [15:0] selected_half = shifted_read_data[15:0];
    reg [31:0] extended_read_data;

    wire mem_req = (state == STATE_REFILL_REQ) ||
                   (state == STATE_WRITE_REQ);
    wire mem_req_write = (state == STATE_WRITE_REQ);
    wire [31:0] mem_req_addr = mem_req_write ? saved_addr :
        ({saved_addr[31:4], 4'b0000} + {28'b0, refill_word, 2'b00});
    wire mem_req_ready;
    wire [31:0] mem_req_rdata;

    assign req_ready = (state == STATE_DONE);
    assign req_rdata = read_result;

    always @(*) begin
        case (saved_op)
            3'b000: extended_read_data = {{24{selected_byte[7]}}, selected_byte};
            3'b001: extended_read_data = {{16{selected_half[15]}}, selected_half};
            3'b010: extended_read_data = cached_word;
            3'b100: extended_read_data = {24'b0, selected_byte};
            3'b101: extended_read_data = {16'b0, selected_half};
            default: extended_read_data = 32'b0;
        endcase
    end

    axi4_lite_master u_cached_master (
        .clk           (clk),
        .rst_n         (rst_n),
        .req           (mem_req),
        .req_write     (mem_req_write),
        .req_addr      (mem_req_addr),
        .req_wdata     (saved_wdata),
        .req_op        (mem_req_write ? saved_op : 3'b010),
        .req_ready     (mem_req_ready),
        .req_rdata     (mem_req_rdata),
        .m_axi_awaddr  (m_axi_awaddr),
        .m_axi_awprot  (m_axi_awprot),
        .m_axi_awsize  (m_axi_awsize),
        .m_axi_awvalid (m_axi_awvalid),
        .m_axi_awready (m_axi_awready),
        .m_axi_wdata   (m_axi_wdata),
        .m_axi_wstrb   (m_axi_wstrb),
        .m_axi_wvalid  (m_axi_wvalid),
        .m_axi_wready  (m_axi_wready),
        .m_axi_bresp   (m_axi_bresp),
        .m_axi_bvalid  (m_axi_bvalid),
        .m_axi_bready  (m_axi_bready),
        .m_axi_araddr  (m_axi_araddr),
        .m_axi_arprot  (m_axi_arprot),
        .m_axi_arsize  (m_axi_arsize),
        .m_axi_arvalid (m_axi_arvalid),
        .m_axi_arready (m_axi_arready),
        .m_axi_rdata   (m_axi_rdata),
        .m_axi_rresp   (m_axi_rresp),
        .m_axi_rvalid  (m_axi_rvalid),
        .m_axi_rready  (m_axi_rready)
    );

    // Keep RAM writes outside the asynchronously reset control process so
    // Vivado infers distributed RAM instead of thousands of flip-flops.
    always @(posedge clk) begin
        if (state == STATE_REFILL_WAIT && mem_req_ready) begin
            data_memory[{line_index, refill_word}] <= mem_req_rdata;
            if (refill_word == 2'd3)
                tag_memory[line_index] <= saved_addr[31:10];
        end
    end

    always @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            state        <= STATE_IDLE;
            saved_addr   <= 32'b0;
            saved_wdata  <= 32'b0;
            saved_op     <= 3'b0;
            refill_word  <= 2'b0;
            read_result  <= 32'b0;
            valid        <= 64'b0;
            hit_count    <= 16'b0;
            miss_count   <= 16'b0;
        end else begin
            case (state)
                STATE_IDLE: begin
                    if (req) begin
                        saved_addr  <= req_addr;
                        saved_wdata <= req_wdata;
                        saved_op    <= req_op;
                        refill_word <= 2'b0;

                        if (req_write) begin
                            if (valid[req_addr[9:4]] &&
                                tag_memory[req_addr[9:4]] == req_addr[31:10])
                                valid[req_addr[9:4]] <= 1'b0;
                            state <= STATE_WRITE_REQ;
                        end else if (valid[req_addr[9:4]] &&
                                     tag_memory[req_addr[9:4]] == req_addr[31:10]) begin
                            // saved_addr is updated at this edge.  Finish on the
                            // next cycle so lane selection uses the new request.
                            hit_count <= hit_count + 1'b1;
                            state <= STATE_READ_FINISH;
                        end else begin
                            valid[req_addr[9:4]] <= 1'b0;
                            miss_count <= miss_count + 1'b1;
                            state <= STATE_REFILL_REQ;
                        end
                    end
                end

                STATE_REFILL_REQ: begin
                    state <= STATE_REFILL_WAIT;
                end

                STATE_REFILL_WAIT: begin
                    if (mem_req_ready) begin
                        if (refill_word == 2'd3) begin
                            valid[line_index] <= 1'b1;
                            state <= STATE_READ_FINISH;
                        end else begin
                            refill_word <= refill_word + 1'b1;
                            state <= STATE_REFILL_REQ;
                        end
                    end
                end

                STATE_READ_FINISH: begin
                    read_result <= extended_read_data;
                    state <= STATE_DONE;
                end

                STATE_WRITE_REQ: begin
                    state <= STATE_WRITE_WAIT;
                end

                STATE_WRITE_WAIT: begin
                    if (mem_req_ready)
                        state <= STATE_DONE;
                end

                default: begin
                    state <= STATE_IDLE;
                end
            endcase

            // DMA writes bypass this cache. Software invalidates all lines
            // after DMA completion so subsequent reads refill from DDR.
            if (invalidate)
                valid <= 64'b0;
        end
    end
endmodule
