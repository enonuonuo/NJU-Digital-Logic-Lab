module music_player (
    input  wire        clk,
    input  wire        rst_n,

    input  wire        control_write,
    input  wire [31:0] control_data,
    input  wire        rate_write,
    input  wire [31:0] rate_data,
    input  wire        sample_write,
    input  wire [15:0] sample_data,
    output wire        playing,
    output wire        sample_request,
    output wire [31:0] status,

    output wire        AUD_PWM,
    output wire        AUD_SD
);

    localparam [31:0] DEFAULT_DIVIDER = 32'd6249;
    localparam [14:0] LAST_SAMPLE     = 15'd31999;
    localparam [11:0] FIFO_DEPTH      = 12'd2048;
    localparam [11:0] REFILL_LEVEL    = 12'd1536;

    reg         playing_reg;
    reg         external_source;
    reg [14:0]  sample_address;
    reg [31:0]  sample_divider;
    reg [31:0]  sample_divider_max;
    reg [15:0]  pcm_sample;
    wire [7:0]  rom_data;

    reg [15:0]  sample_fifo [0:2047];
    reg [10:0]  write_pointer;
    reg [10:0]  read_pointer;
    reg [11:0]  fifo_count;
    reg         underrun;

    reg [7:0]   pwm_counter;
    reg [7:0]   pwm_duty;
    reg [7:0]   pwm_error;

    wire [16:0] pwm_sum = {1'b0, pcm_sample} + {9'd0, pwm_error};

    wire [11:0] fifo_free = FIFO_DEPTH - fifo_count;
    wire sample_tick = playing_reg &&
                       (sample_divider >= sample_divider_max);
    wire fifo_pop = sample_tick && external_source &&
                    (fifo_count != 12'd0) && !control_write && !rate_write;
    wire fifo_push = sample_write &&
                     (fifo_count < FIFO_DEPTH) && !control_write;

    assign playing        = playing_reg;
    assign sample_request = external_source && (fifo_count < REFILL_LEVEL);
    assign status         = {4'b0, fifo_free, 13'b0, underrun,
                             sample_request, playing_reg};

    assign AUD_SD  = playing_reg;
    assign AUD_PWM = playing_reg && (pwm_counter < pwm_duty);

    // The original 8 kHz melody remains available as a no-file test source.
    music_rom u_music_rom (
        .clka  (clk),
        .addra (sample_address),
        .douta (rom_data)
    );

    // 2048 x 16-bit FIFO: 42.7 ms at 48 kHz.  CPU writes can happen in
    // bursts while hardware consumption remains on the exact sample clock.
    // Control bit 0: play; bit 1: restart/flush; bit 2: external PCM FIFO.
    always @(posedge clk) begin
        if (!rst_n) begin
            playing_reg        <= 1'b0;
            external_source    <= 1'b0;
            sample_address     <= 15'd0;
            sample_divider     <= 32'd0;
            sample_divider_max <= DEFAULT_DIVIDER;
            pcm_sample         <= 16'h8000;
            write_pointer      <= 11'd0;
            read_pointer       <= 11'd0;
            fifo_count         <= 12'd0;
            underrun           <= 1'b0;
        end else if (control_write) begin
            playing_reg      <= control_data[0];
            external_source  <= control_data[2];
            sample_divider   <= 32'd0;

            if (control_data[1] || (control_data[2] != external_source)) begin
                sample_address <= 15'd0;
                pcm_sample     <= 16'h8000;
                write_pointer  <= 11'd0;
                read_pointer   <= 11'd0;
                fifo_count     <= 12'd0;
                underrun       <= 1'b0;
            end

            if (!control_data[0])
                pcm_sample <= 16'h8000;
        end else begin
            if (rate_write) begin
                sample_divider_max <= rate_data;
                sample_divider     <= 32'd0;
            end else if (playing_reg) begin
                if (sample_tick) begin
                    sample_divider <= 32'd0;

                    if (external_source) begin
                        if (fifo_count != 12'd0) begin
                            pcm_sample   <= sample_fifo[read_pointer];
                            read_pointer <= read_pointer + 11'd1;
                        end else begin
                            // Hold the last sample on an underrun instead of
                            // producing a full-scale transition or random data.
                            underrun <= 1'b1;
                        end
                    end else begin
                        pcm_sample <= {rom_data, rom_data};

                        if (sample_address == LAST_SAMPLE)
                            sample_address <= 15'd0;
                        else
                            sample_address <= sample_address + 15'd1;
                    end
                end else begin
                    sample_divider <= sample_divider + 32'd1;
                end
            end else begin
                sample_divider <= 32'd0;
                pcm_sample     <= 16'h8000;
            end

            if (fifo_push) begin
                sample_fifo[write_pointer] <= sample_data;
                write_pointer <= write_pointer + 11'd1;
            end

            case ({fifo_push, fifo_pop})
                2'b10: fifo_count <= fifo_count + 12'd1;
                2'b01: fifo_count <= fifo_count - 12'd1;
                default: fifo_count <= fifo_count;
            endcase
        end
    end

    // Keep the board-proven 50 MHz / 256 = 195.3125 kHz PWM carrier.  The
    // duty cycle is still quantized to 8 bits, but first-order error feedback
    // carries each truncation residual into the next PWM period.  This keeps
    // the full 16-bit PCM path and reduces quantization error without the
    // high-frequency PDM energy that obscured speech on the board.
    always @(posedge clk) begin
        if (!rst_n) begin
            pwm_counter <= 8'd0;
            pwm_duty    <= 8'd128;
            pwm_error   <= 8'd0;
        end else if ((control_write && control_data[1]) || !playing_reg) begin
            pwm_counter <= 8'd0;
            pwm_duty    <= 8'd128;
            pwm_error   <= 8'd0;
        end else begin
            pwm_counter <= pwm_counter + 8'd1;
            if (pwm_counter == 8'd255) begin
                if (pwm_sum >= 17'd65280) begin
                    // 255 is the largest representable duty cycle.  Clearing
                    // the residual prevents saturation from winding up.
                    pwm_duty  <= 8'd255;
                    pwm_error <= 8'd0;
                end else begin
                    pwm_duty  <= pwm_sum[15:8];
                    pwm_error <= pwm_sum[7:0];
                end
            end
        end
    end

endmodule
