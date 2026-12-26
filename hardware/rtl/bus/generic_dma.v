`timescale 1ns/1ps
// Single-channel AXI4 DMA with copy, fill and PackBits RLE modes.
// The destination must be word aligned; source reads may be byte aligned.
module generic_dma (
    input  wire        clk,
    input  wire        rst_n,

    input  wire        reg_write,
    input  wire [7:0]  reg_addr,
    input  wire [31:0] reg_wdata,
    output reg  [31:0] reg_rdata,

    output wire [31:0] m_axi_awaddr,
    output wire [7:0]  m_axi_awlen,
    output wire [2:0]  m_axi_awsize,
    output wire [1:0]  m_axi_awburst,
    output wire        m_axi_awvalid,
    input  wire        m_axi_awready,
    output wire [31:0] m_axi_wdata,
    output wire [3:0]  m_axi_wstrb,
    output wire        m_axi_wlast,
    output wire        m_axi_wvalid,
    input  wire        m_axi_wready,
    input  wire [1:0]  m_axi_bresp,
    input  wire        m_axi_bvalid,
    output wire        m_axi_bready,
    output wire [31:0] m_axi_araddr,
    output wire [7:0]  m_axi_arlen,
    output wire [2:0]  m_axi_arsize,
    output wire [1:0]  m_axi_arburst,
    output wire        m_axi_arvalid,
    input  wire        m_axi_arready,
    input  wire [31:0] m_axi_rdata,
    input  wire [1:0]  m_axi_rresp,
    input  wire        m_axi_rlast,
    input  wire        m_axi_rvalid,
    output wire        m_axi_rready
);
    localparam [1:0] MODE_COPY = 2'd0;
    localparam [1:0] MODE_FILL = 2'd1;
    localparam [1:0] MODE_RLE  = 2'd2;

    localparam [3:0] STATE_IDLE      = 4'd0;
    localparam [3:0] STATE_READ_ADDR = 4'd1;
    localparam [3:0] STATE_READ_DATA = 4'd2;
    localparam [3:0] STATE_PROCESS   = 4'd3;
    localparam [3:0] STATE_RUN_VALUE = 4'd4;
    localparam [3:0] STATE_FLUSH     = 4'd5;
    localparam [3:0] STATE_AW        = 4'd6;
    localparam [3:0] STATE_WRITE     = 4'd7;
    localparam [3:0] STATE_BRESP     = 4'd8;
    localparam [3:0] STATE_DONE      = 4'd9;
    localparam [3:0] STATE_ERROR     = 4'd10;

    reg [3:0] state;
    reg [1:0] mode;
    reg [31:0] source_address;
    reg [31:0] length;
    reg [31:0] output_length;
    reg [31:0] fill_value;

    reg [31:0] read_address;
    reg [31:0] destination_address;
    reg [31:0] source_remaining;
    reg [31:0] output_remaining;
    reg [31:0] output_position;
    reg        first_read;

    reg [31:0] input_word;
    reg [1:0]  input_lane;
    reg [2:0]  input_limit;
    reg        input_available;
    reg        read_return_run_value;

    reg        packet_active;
    reg        packet_run;
    reg [7:0]  packet_count;
    reg [7:0]  packet_value;

    reg [31:0] write_buffer [0:15];
    reg [3:0]  write_strobes [0:15];
    reg [3:0]  buffer_word_index;
    reg [4:0]  burst_words;
    reg [3:0]  write_beat_index;

    reg [31:0] cycle_count;
    reg [31:0] bytes_read;
    reg [31:0] bytes_written;

    wire busy = (state != STATE_IDLE) && (state != STATE_DONE) &&
                (state != STATE_ERROR);
    wire start_request = reg_write && (reg_addr == 8'h00) && reg_wdata[0];
    wire [7:0] current_input_byte = input_word >> {input_lane, 3'b000};
    wire [7:0] current_fill_byte = fill_value >>
        {output_position[1:0], 3'b000};

    assign m_axi_awaddr  = destination_address;
    assign m_axi_awlen   = {3'b000, burst_words} - 8'd1;
    assign m_axi_awsize  = 3'b010;
    assign m_axi_awburst = 2'b01;
    assign m_axi_awvalid = (state == STATE_AW);
    assign m_axi_wdata   = write_buffer[write_beat_index];
    assign m_axi_wstrb   = write_strobes[write_beat_index];
    assign m_axi_wlast   = ({1'b0, write_beat_index} + 5'd1) == burst_words;
    assign m_axi_wvalid  = (state == STATE_WRITE);
    assign m_axi_bready  = (state == STATE_BRESP);

    assign m_axi_araddr  = read_address;
    assign m_axi_arlen   = 8'd0;
    assign m_axi_arsize  = 3'b010;
    assign m_axi_arburst = 2'b01;
    assign m_axi_arvalid = (state == STATE_READ_ADDR);
    assign m_axi_rready  = (state == STATE_READ_DATA);

    always @(*) begin
        case (reg_addr)
            8'h00: reg_rdata = 32'b0;
            8'h04: reg_rdata = {30'b0, mode};
            8'h08: reg_rdata = source_address;
            8'h0c: reg_rdata = destination_address;
            8'h10: reg_rdata = length;
            8'h14: reg_rdata = output_length;
            8'h18: reg_rdata = fill_value;
            8'h1c: reg_rdata = {29'b0, state == STATE_ERROR,
                               state == STATE_DONE, busy};
            8'h20: reg_rdata = cycle_count;
            8'h24: reg_rdata = bytes_read;
            8'h28: reg_rdata = bytes_written;
            8'h2c: reg_rdata = {9'b0, input_limit, input_lane,
                               first_read, input_available,
                               m_axi_bready, m_axi_bvalid,
                               m_axi_wready, m_axi_wvalid,
                               m_axi_awready, m_axi_awvalid,
                               m_axi_rready, m_axi_rvalid,
                               m_axi_arready, m_axi_arvalid, state};
            8'h30: reg_rdata = read_address;
            8'h34: reg_rdata = source_remaining;
            8'h38: reg_rdata = output_remaining;
            default: reg_rdata = 32'b0;
        endcase
    end

    // Consume the current input byte.  These assignments are used in only one
    // processing branch per cycle.
    task consume_input;
        begin
            source_remaining <= source_remaining - 1'b1;
            bytes_read <= bytes_read + 1'b1;
            if ({1'b0, input_lane} + 3'd1 >= input_limit) begin
                input_available <= 1'b0;
                input_lane <= 2'b0;
            end else begin
                input_lane <= input_lane + 1'b1;
            end
        end
    endtask

    // Append one byte to the 16-word write-combining buffer.
    task emit_byte;
        input [7:0] value;
        begin
            case (output_position[1:0])
                2'd0: write_buffer[buffer_word_index][7:0] <= value;
                2'd1: write_buffer[buffer_word_index][15:8] <= value;
                2'd2: write_buffer[buffer_word_index][23:16] <= value;
                default: write_buffer[buffer_word_index][31:24] <= value;
            endcase
            if (output_position[1:0] == 2'd0)
                write_strobes[buffer_word_index] <= 4'b0001;
            else
                write_strobes[buffer_word_index][output_position[1:0]] <= 1'b1;

            if (output_position[1:0] == 2'd3)
                buffer_word_index <= buffer_word_index + 1'b1;
            output_position <= output_position + 1'b1;
            output_remaining <= output_remaining - 1'b1;
            bytes_written <= bytes_written + 1'b1;

            if ((output_position[1:0] == 2'd3 &&
                 buffer_word_index == 4'd15) || output_remaining == 1'b1) begin
                burst_words <= {1'b0, buffer_word_index} + 5'd1;
                state <= STATE_FLUSH;
            end
        end
    endtask

    always @(posedge clk or negedge rst_n) begin
        if (!rst_n) begin
            state <= STATE_IDLE;
            mode <= MODE_COPY;
            source_address <= 32'b0;
            length <= 32'b0;
            output_length <= 32'b0;
            fill_value <= 32'b0;
            read_address <= 32'b0;
            destination_address <= 32'b0;
            source_remaining <= 32'b0;
            output_remaining <= 32'b0;
            output_position <= 32'b0;
            first_read <= 1'b0;
            input_word <= 32'b0;
            input_lane <= 2'b0;
            input_limit <= 3'b0;
            input_available <= 1'b0;
            read_return_run_value <= 1'b0;
            packet_active <= 1'b0;
            packet_run <= 1'b0;
            packet_count <= 8'b0;
            packet_value <= 8'b0;
            buffer_word_index <= 4'b0;
            burst_words <= 5'b0;
            write_beat_index <= 4'b0;
            cycle_count <= 32'b0;
            bytes_read <= 32'b0;
            bytes_written <= 32'b0;
        end else begin
            if (busy)
                cycle_count <= cycle_count + 1'b1;

            if (reg_write) begin
                case (reg_addr)
                    8'h04: if (!busy) mode <= reg_wdata[1:0];
                    8'h08: if (!busy) source_address <= reg_wdata;
                    8'h0c: if (!busy) destination_address <= reg_wdata;
                    8'h10: if (!busy) length <= reg_wdata;
                    8'h14: if (!busy) output_length <= reg_wdata;
                    8'h18: if (!busy) fill_value <= reg_wdata;
                    default: begin end
                endcase
            end

            case (state)
                STATE_IDLE, STATE_DONE, STATE_ERROR: begin
                    if (start_request) begin
                        cycle_count <= 32'b0;
                        bytes_read <= 32'b0;
                        bytes_written <= 32'b0;
                        output_position <= 32'b0;
                        buffer_word_index <= 4'b0;
                        write_beat_index <= 4'b0;
                        input_available <= 1'b0;
                        read_return_run_value <= 1'b0;
                        packet_active <= 1'b0;
                        first_read <= 1'b1;
                        read_address <= {source_address[31:2], 2'b00};
                        if (destination_address[1:0] != 0 || mode > MODE_RLE ||
                            length == 0 || (mode == MODE_RLE && output_length == 0)) begin
                            state <= STATE_ERROR;
                        end else begin
                            source_remaining <= length;
                            output_remaining <= mode == MODE_RLE ? output_length : length;
                            state <= mode == MODE_FILL ? STATE_PROCESS : STATE_READ_ADDR;
                        end
                    end
                end

                STATE_READ_ADDR: begin
                    if (source_remaining == 0) begin
                        state <= STATE_ERROR;
                    end else if (m_axi_arvalid && m_axi_arready) begin
                        state <= STATE_READ_DATA;
                    end
                end

                STATE_READ_DATA: begin
                    if (m_axi_rvalid) begin
                        if (m_axi_rresp != 2'b00) begin
                            state <= STATE_ERROR;
                        end else begin
                            input_word <= m_axi_rdata;
                            input_lane <= first_read ? source_address[1:0] : 2'b0;
                            input_limit <=
                                (first_read && source_remaining <
                                 (32'd4 - {30'b0, source_address[1:0]})) ?
                                ({1'b0, source_address[1:0]} +
                                 source_remaining[2:0]) :
                                ((!first_read && source_remaining < 32'd4) ?
                                 source_remaining[2:0] : 3'd4);
                            input_available <= 1'b1;
                            first_read <= 1'b0;
                            read_address <= read_address + 4;
                            state <= read_return_run_value ? STATE_RUN_VALUE :
                                                              STATE_PROCESS;
                        end
                    end
                end

                STATE_PROCESS: begin
                    if (output_remaining == 0) begin
                        state <= STATE_FLUSH;
                        burst_words <= {1'b0, buffer_word_index} + 5'd1;
                    end else if (mode == MODE_FILL) begin
                        emit_byte(current_fill_byte);
                    end else if (mode == MODE_COPY) begin
                        if (!input_available) begin
                            read_return_run_value <= 1'b0;
                            state <= STATE_READ_ADDR;
                        end else begin
                            emit_byte(current_input_byte);
                            consume_input();
                        end
                    end else if (packet_active) begin
                        if (packet_count > output_remaining) begin
                            state <= STATE_ERROR;
                        end else if (packet_run) begin
                            emit_byte(packet_value);
                            packet_count <= packet_count - 1'b1;
                            if (packet_count == 1'b1)
                                packet_active <= 1'b0;
                        end else if (!input_available) begin
                            read_return_run_value <= 1'b0;
                            state <= STATE_READ_ADDR;
                        end else begin
                            emit_byte(current_input_byte);
                            consume_input();
                            packet_count <= packet_count - 1'b1;
                            if (packet_count == 1'b1)
                                packet_active <= 1'b0;
                        end
                    end else if (!input_available) begin
                        read_return_run_value <= 1'b0;
                        state <= STATE_READ_ADDR;
                    end else if (current_input_byte <= 8'd127) begin
                        packet_count <= current_input_byte + 1'b1;
                        packet_run <= 1'b0;
                        packet_active <= 1'b1;
                        consume_input();
                    end else begin
                        packet_count <= 9'd257 - {1'b0, current_input_byte};
                        packet_run <= 1'b1;
                        consume_input();
                        state <= STATE_RUN_VALUE;
                    end
                end

                STATE_RUN_VALUE: begin
                    if (packet_count > output_remaining) begin
                        state <= STATE_ERROR;
                    end else if (!input_available) begin
                        // A run control at lane 3 needs its value from the next
                        // word. Resume RUN_VALUE rather than parsing that value
                        // as another PackBits control byte.
                        read_return_run_value <= 1'b1;
                        state <= STATE_READ_ADDR;
                    end else begin
                        packet_value <= current_input_byte;
                        packet_active <= 1'b1;
                        consume_input();
                        state <= STATE_PROCESS;
                    end
                end

                STATE_FLUSH: begin
                    state <= STATE_AW;
                end

                STATE_AW: begin
                    if (m_axi_awvalid && m_axi_awready) begin
                        write_beat_index <= 4'b0;
                        state <= STATE_WRITE;
                    end
                end

                STATE_WRITE: begin
                    if (m_axi_wvalid && m_axi_wready) begin
                        if (m_axi_wlast) begin
                            state <= STATE_BRESP;
                        end else begin
                            write_beat_index <= write_beat_index + 1'b1;
                        end
                    end
                end

                STATE_BRESP: begin
                    if (m_axi_bvalid) begin
                        destination_address <= destination_address +
                                               {25'b0, burst_words, 2'b00};
                        buffer_word_index <= 4'b0;
                        if (m_axi_bresp != 2'b00) begin
                            state <= STATE_ERROR;
                        end else if (output_remaining == 0) begin
                            state <= STATE_DONE;
                        end else begin
                            state <= STATE_PROCESS;
                        end
                    end
                end

                default: state <= STATE_ERROR;
            endcase
        end
    end

    wire unused_response = &{1'b0, m_axi_rlast};
endmodule
