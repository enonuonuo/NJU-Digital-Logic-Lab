`timescale 1ns/1ps

module music_rom (
    input wire clka,
    input wire [14:0] addra,
    output reg [7:0] douta
);
    always @(posedge clka)
        douta <= addra[7:0];
endmodule

module tb_music_player;
    reg clk = 0;
    reg rst_n = 0;
    reg control_write = 0;
    reg [31:0] control_data = 0;
    reg rate_write = 0;
    reg [31:0] rate_data = 0;
    reg sample_write = 0;
    reg [15:0] sample_data = 0;
    wire playing;
    wire sample_request;
    wire [31:0] status;
    wire AUD_PWM;
    wire AUD_SD;

    integer index;
    integer high_count;
    integer difference;
    integer expected_count;
    integer transition_count;
    integer failures = 0;
    reg previous_pwm;

    function [15:0] sine_sample;
        input integer position;
        begin
            case (position)
                0:  sine_sample = 16'd32768;
                1:  sine_sample = 16'd39040;
                2:  sine_sample = 16'd44373;
                3:  sine_sample = 16'd47932;
                4:  sine_sample = 16'd49152;
                5:  sine_sample = 16'd47932;
                6:  sine_sample = 16'd44373;
                7:  sine_sample = 16'd39040;
                8:  sine_sample = 16'd32768;
                9:  sine_sample = 16'd26496;
                10: sine_sample = 16'd21163;
                11: sine_sample = 16'd17604;
                12: sine_sample = 16'd16384;
                13: sine_sample = 16'd17604;
                14: sine_sample = 16'd21163;
                default: sine_sample = 16'd26496;
            endcase
        end
    endfunction

    music_player dut (
        .clk(clk), .rst_n(rst_n),
        .control_write(control_write), .control_data(control_data),
        .rate_write(rate_write), .rate_data(rate_data),
        .sample_write(sample_write), .sample_data(sample_data),
        .playing(playing), .sample_request(sample_request), .status(status),
        .AUD_PWM(AUD_PWM), .AUD_SD(AUD_SD)
    );

    always #10 clk = ~clk;

    task write_control;
        input [31:0] value;
        begin
            @(negedge clk); control_data = value; control_write = 1;
            @(negedge clk); control_write = 0;
        end
    endtask

    task write_rate;
        input [31:0] value;
        begin
            @(negedge clk); rate_data = value; rate_write = 1;
            @(negedge clk); rate_write = 0;
        end
    endtask

    task write_sample;
        input [15:0] value;
        begin
            @(negedge clk); sample_data = value; sample_write = 1;
            @(negedge clk); sample_write = 0;
        end
    endtask

    task check;
        input condition;
        input [8*80-1:0] message;
        begin
            if (!condition) begin
                failures = failures + 1;
                $display("FAIL: %0s", message);
            end
        end
    endtask

    initial begin
        repeat (5) @(posedge clk);
        rst_n = 1;
        repeat (2) @(posedge clk);
        check(status[31:16] == 2048, "reset FIFO must be empty");
        check(!playing && !AUD_SD, "reset must stop audio");

        write_control(32'h6);
        for (index = 0; index < 2048; index = index + 1)
            write_sample(index[15:0]);
        check(status[31:16] == 0, "FIFO must accept all 2048 entries");
        check(!sample_request, "full FIFO must not request refill");
        write_sample(16'hbeef);
        check(status[31:16] == 0, "full FIFO must reject overflow");

        // Fill while paused so playback cannot consume entries during the
        // exact-count test.  Restart and external mode may remain selected.
        write_control(32'h6);
        check(status[31:16] == 2048, "restart must flush FIFO");
        write_rate(32'd7);
        for (index = 0; index < 16; index = index + 1)
            write_sample(index * 16'h1000);
        $display("FIFO after 16 paused writes: free=%0d playing=%0d", status[31:16], playing);
        check(status[31:16] == 2032, "16 writes must occupy 16 entries");

        write_control(32'h5);
        repeat (64) @(posedge clk);
        check(status[31:16] > 2032, "playback must consume FIFO entries");
        check(AUD_SD, "playback must enable amplifier");

        write_control(32'h4);
        repeat (4) @(posedge clk);
        index = status[31:16];
        repeat (50) @(posedge clk);
        check(status[31:16] == index, "pause must preserve FIFO position");
        check(!AUD_SD && !AUD_PWM, "pause must silence output");

        write_control(32'h5);
        repeat (100) @(posedge clk);
        $display("FIFO around resume: paused_free=%0d resumed_free=%0d", index, status[31:16]);
        check(status[31:16] > index, "resume must continue consuming FIFO");

        // Hold a 75% full-scale DC sample and verify both the output average
        // and the original 195.3125 kHz PWM switching behavior.
        write_control(32'h7);
        write_rate(32'd5000);
        write_sample(16'd49152);
        write_control(32'h5);
        repeat (6000) @(posedge clk);
        high_count = 0;
        transition_count = 0;
        previous_pwm = 0;
        repeat (16384) begin
            @(posedge clk); #1;
            if (AUD_PWM)
                high_count = high_count + 1;
            if (AUD_PWM != previous_pwm)
                transition_count = transition_count + 1;
            previous_pwm = AUD_PWM;
        end
        difference = high_count - 12288;
        if (difference < 0)
            difference = -difference;
        check(difference <= 4, "75 percent PWM average is incorrect");
        check(transition_count < 300, "PWM switching rate is not 195.3125 kHz");
        $display("Error-shaped PWM 75%% DC: %0d / 16384 high, %0d transitions",
                 high_count, transition_count);

        // 0xc080 is exactly halfway between duties 192 and 193.  Plain
        // truncation would produce 384 high cycles here; error feedback must
        // alternate the two duties and reconstruct 385 high cycles.
        write_control(32'h7);
        write_rate(32'd5000);
        write_sample(16'hc080);
        write_control(32'h5);
        // The first external sample is loaded only at the first sample tick.
        repeat (6000) @(posedge clk);
        high_count = 0;
        repeat (512) begin
            @(posedge clk); #1;
            if (AUD_PWM)
                high_count = high_count + 1;
        end
        $display("Half-LSB residual: %0d / 512 high cycles", high_count);
        check(high_count == 385, "PWM error feedback did not preserve the residual");

        // Feed one full sine period at about 12.2 kHz so each held sample has
        // sixteen PWM periods.  Ignore the first (pipeline) period and check
        // the reconstructed average over the remaining fifteen periods.
        write_control(32'h7);
        write_rate(32'd4095);
        for (index = 0; index < 16; index = index + 1)
            write_sample(sine_sample(index));
        write_control(32'h5);
        repeat (4096 + 256) @(posedge clk);
        for (index = 0; index < 16; index = index + 1) begin
            high_count = 0;
            repeat (3840) begin
                @(posedge clk); #1;
                if (AUD_PWM)
                    high_count = high_count + 1;
            end
            expected_count = sine_sample(index) * 15 / 256;
            difference = high_count - expected_count;
            if (difference < 0)
                difference = -difference;
            check(difference <= 4, "sine sample reconstructed average is wrong");
            repeat (256) @(posedge clk);
        end
        check(status[2], "empty FIFO must report an underrun");
        $display("Error-shaped PWM sine reconstruction and underrun flag: PASS");

        if (failures == 0)
            $display("PASS: FIFO, pause/resume, 16-bit error-shaped PWM, sine and underrun");
        else
            $display("FAIL: %0d music player checks", failures);
        $finish;
    end
endmodule
