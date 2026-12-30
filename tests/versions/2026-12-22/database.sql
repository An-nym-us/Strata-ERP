CREATE FUNCTION strata_note_change() RETURNS trigger
    LANGUAGE plpgsql
    SET search_path FROM CURRENT
    AS $$ BEGIN INSERT INTO strata_change VALUES (pg_current_xact_id()::text::bigint) ON CONFLICT DO NOTHING; DELETE FROM strata_change WHERE transaction IN (SELECT transaction FROM strata_change WHERE transaction <> pg_current_xact_id()::text::bigint FOR UPDATE SKIP LOCKED); RETURN NULL; END $$;
CREATE TABLE fetchmail_server (
    id bigint NOT NULL,
    name text,
    email text,
    server text,
    port bigint,
    encryption text,
    "user" text,
    sealed text,
    provider_id bigint,
    permission_id bigint,
    certificate text,
    priority bigint,
    active boolean,
    date timestamp without time zone,
    error_message text,
    note text,
    edition bigint,
    next_number bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint,
    CONSTRAINT fetchmail_server_check_port CHECK (((port > 0) AND ((port < 65536) OR (port IS NULL))))
);
COMMENT ON CONSTRAINT fetchmail_server_check_port ON fetchmail_server IS 'strata: CHECK ("port" > 0 AND ("port" < 65536 OR "port" IS NULL))';
CREATE SEQUENCE fetchmail_server_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE fetchmail_server_id_seq OWNED BY fetchmail_server.id;
CREATE TABLE helpdesk_sla (
    id bigint NOT NULL,
    name text,
    active boolean,
    team_id bigint,
    priority text,
    stage_id bigint,
    "time" double precision,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint,
    CONSTRAINT helpdesk_sla_check_time CHECK (("time" > (0)::double precision))
);
COMMENT ON CONSTRAINT helpdesk_sla_check_time ON helpdesk_sla IS 'strata: CHECK ("time" > 0)';
CREATE TABLE helpdesk_sla_exclude_stage_rel (
    sla_id bigint NOT NULL,
    stage_id bigint NOT NULL
);
CREATE TABLE helpdesk_sla_helpdesk_tag_rel (
    helpdesk_sla_id bigint NOT NULL,
    helpdesk_tag_id bigint NOT NULL
);
CREATE SEQUENCE helpdesk_sla_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE helpdesk_sla_id_seq OWNED BY helpdesk_sla.id;
CREATE TABLE helpdesk_sla_res_partner_rel (
    helpdesk_sla_id bigint NOT NULL,
    res_partner_id bigint NOT NULL
);
CREATE TABLE helpdesk_sla_status (
    id bigint NOT NULL,
    ticket_id bigint,
    sla_id bigint,
    team_id bigint,
    user_id bigint,
    deadline timestamp without time zone,
    reached_datetime timestamp without time zone,
    status text,
    paused_hours double precision,
    paused_since timestamp without time zone,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE helpdesk_sla_status_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE helpdesk_sla_status_id_seq OWNED BY helpdesk_sla_status.id;
CREATE TABLE helpdesk_stage (
    id bigint NOT NULL,
    name text,
    sequence bigint,
    fold boolean,
    active boolean,
    template_id bigint,
    asks_rating boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE helpdesk_stage_helpdesk_team_rel (
    helpdesk_stage_id bigint NOT NULL,
    helpdesk_team_id bigint NOT NULL
);
CREATE SEQUENCE helpdesk_stage_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE helpdesk_stage_id_seq OWNED BY helpdesk_stage.id;
CREATE TABLE helpdesk_tag (
    id bigint NOT NULL,
    name text,
    color bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE helpdesk_tag_assignment (
    id bigint NOT NULL,
    team_id bigint,
    tag_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE helpdesk_tag_assignment_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE helpdesk_tag_assignment_id_seq OWNED BY helpdesk_tag_assignment.id;
CREATE TABLE helpdesk_tag_assignment_res_users_rel (
    helpdesk_tag_assignment_id bigint CONSTRAINT helpdesk_tag_assignment_res_helpdesk_tag_assignment_id_not_null NOT NULL,
    res_users_id bigint NOT NULL
);
CREATE TABLE helpdesk_tag_helpdesk_ticket_rel (
    helpdesk_ticket_id bigint NOT NULL,
    helpdesk_tag_id bigint NOT NULL
);
CREATE SEQUENCE helpdesk_tag_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE helpdesk_tag_id_seq OWNED BY helpdesk_tag.id;
CREATE TABLE helpdesk_team (
    id bigint NOT NULL,
    name text,
    description text,
    active boolean,
    sequence bigint,
    color bigint,
    company_id bigint,
    privacy_visibility text,
    auto_assignment boolean,
    assign_method text,
    alias_name text,
    alias_id bigint,
    resource_calendar_id bigint,
    use_sla boolean,
    use_rating boolean,
    auto_close_ticket boolean,
    auto_close_day bigint,
    to_stage_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint,
    CONSTRAINT helpdesk_team_check_auto_close_day CHECK ((auto_close_day > 0))
);
COMMENT ON CONSTRAINT helpdesk_team_check_auto_close_day ON helpdesk_team IS 'strata: CHECK ("auto_close_day" > 0)';
CREATE TABLE helpdesk_team_attachment_ids_rel (
    helpdesk_team_id bigint NOT NULL,
    ir_attachment_id bigint NOT NULL
);
CREATE TABLE helpdesk_team_follower_rel (
    res_id bigint NOT NULL,
    user_id bigint NOT NULL
);
CREATE TABLE helpdesk_team_from_stage_rel (
    team_id bigint NOT NULL,
    stage_id bigint NOT NULL
);
CREATE SEQUENCE helpdesk_team_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE helpdesk_team_id_seq OWNED BY helpdesk_team.id;
CREATE TABLE helpdesk_team_message (
    id bigint NOT NULL,
    kind text,
    body text,
    author_id bigint,
    from_name text,
    email_from text,
    partner_id bigint,
    earlier text,
    named jsonb,
    activity jsonb,
    edited_on timestamp without time zone,
    changed_field text,
    changes jsonb,
    res_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE helpdesk_team_message_attachment_ids_rel (
    helpdesk_team_message_id bigint CONSTRAINT helpdesk_team_message_attachm_helpdesk_team_message_id_not_null NOT NULL,
    ir_attachment_id bigint CONSTRAINT helpdesk_team_message_attachment_ids__ir_attachment_id_not_null NOT NULL
);
CREATE SEQUENCE helpdesk_team_message_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE helpdesk_team_message_id_seq OWNED BY helpdesk_team_message.id;
CREATE TABLE helpdesk_team_res_users_rel (
    helpdesk_team_id bigint NOT NULL,
    res_users_id bigint NOT NULL
);
CREATE TABLE helpdesk_ticket (
    id bigint NOT NULL,
    name text,
    ticket_ref text,
    description text,
    active boolean,
    team_id bigint,
    company_id bigint,
    user_id bigint,
    stage_id bigint,
    priority text,
    color bigint,
    partner_id bigint,
    partner_name text,
    partner_email text,
    opened_on timestamp without time zone,
    assign_date timestamp without time zone,
    first_response_date timestamp without time zone,
    close_date timestamp without time zone,
    date_last_stage_update timestamp without time zone,
    assign_hours double precision,
    first_response_hours double precision,
    close_hours double precision,
    sla_deadline timestamp without time zone,
    sla_state text,
    rating text,
    rating_text text,
    rating_date timestamp without time zone,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE helpdesk_ticket_activity (
    id bigint NOT NULL,
    activity_type_id bigint,
    summary text,
    note text,
    date_deadline date,
    user_id bigint,
    res_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE helpdesk_ticket_activity_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE helpdesk_ticket_activity_id_seq OWNED BY helpdesk_ticket_activity.id;
CREATE TABLE helpdesk_ticket_attachment_ids_rel (
    helpdesk_ticket_id bigint NOT NULL,
    ir_attachment_id bigint NOT NULL
);
CREATE TABLE helpdesk_ticket_follower_rel (
    res_id bigint NOT NULL,
    user_id bigint NOT NULL
);
CREATE SEQUENCE helpdesk_ticket_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE helpdesk_ticket_id_seq OWNED BY helpdesk_ticket.id;
CREATE TABLE helpdesk_ticket_message (
    id bigint NOT NULL,
    kind text,
    body text,
    author_id bigint,
    from_name text,
    email_from text,
    partner_id bigint,
    earlier text,
    named jsonb,
    activity jsonb,
    edited_on timestamp without time zone,
    changed_field text,
    changes jsonb,
    res_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE helpdesk_ticket_message_attachment_ids_rel (
    helpdesk_ticket_message_id bigint CONSTRAINT helpdesk_ticket_message_att_helpdesk_ticket_message_id_not_null NOT NULL,
    ir_attachment_id bigint CONSTRAINT helpdesk_ticket_message_attachment_id_ir_attachment_id_not_null NOT NULL
);
CREATE SEQUENCE helpdesk_ticket_message_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE helpdesk_ticket_message_id_seq OWNED BY helpdesk_ticket_message.id;
CREATE TABLE ir_acme_account (
    id bigint NOT NULL,
    directory text,
    address text,
    sealed_key text,
    asking_until timestamp without time zone,
    last_problem text,
    failures bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_acme_account_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_acme_account_id_seq OWNED BY ir_acme_account.id;
CREATE TABLE ir_acme_challenge (
    id bigint NOT NULL,
    token text,
    answer text,
    until timestamp without time zone,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_acme_challenge_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_acme_challenge_id_seq OWNED BY ir_acme_challenge.id;
CREATE TABLE ir_act_client (
    id bigint NOT NULL,
    name text,
    type text,
    tag text,
    params text,
    target text,
    res_model text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_act_client_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_act_client_id_seq OWNED BY ir_act_client.id;
CREATE TABLE ir_act_server (
    id bigint NOT NULL,
    name text,
    type text,
    sequence bigint,
    model_id bigint,
    model_name text,
    state text,
    update_path text,
    value text,
    method text,
    binding_model_id bigint,
    binding_type text,
    binding_view_types text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE ir_act_server_group_rel (
    act_id bigint NOT NULL,
    gid bigint NOT NULL
);
CREATE SEQUENCE ir_act_server_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_act_server_id_seq OWNED BY ir_act_server.id;
CREATE TABLE ir_act_url (
    id bigint NOT NULL,
    name text,
    type text,
    url text,
    target text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_act_url_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_act_url_id_seq OWNED BY ir_act_url.id;
CREATE TABLE ir_act_window (
    id bigint NOT NULL,
    name text,
    type text,
    res_model text,
    view_mode text,
    view_id bigint,
    search_view_id bigint,
    domain text,
    context text,
    res_id bigint,
    target text,
    "limit" bigint,
    help text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_act_window_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_act_window_id_seq OWNED BY ir_act_window.id;
CREATE TABLE ir_attachment (
    id bigint NOT NULL,
    name text,
    res_model text,
    res_field text,
    res_id bigint,
    mimetype text,
    file_size bigint,
    received bigint,
    ready boolean,
    store_key text,
    small_key text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE ir_attachment_going (
    id bigint NOT NULL,
    store_key text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_attachment_going_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_attachment_going_id_seq OWNED BY ir_attachment_going.id;
CREATE SEQUENCE ir_attachment_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_attachment_id_seq OWNED BY ir_attachment.id;
CREATE TABLE ir_certificate (
    id bigint NOT NULL,
    name text,
    names text,
    certificate text,
    sealed_key text,
    fingerprint text,
    issuer text,
    ends_at timestamp without time zone,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_certificate_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_certificate_id_seq OWNED BY ir_certificate.id;
CREATE TABLE ir_config_parameter (
    id bigint NOT NULL,
    key text,
    value text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_config_parameter_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_config_parameter_id_seq OWNED BY ir_config_parameter.id;
CREATE TABLE ir_cron (
    id bigint NOT NULL,
    name text,
    model text,
    method text,
    interval_number bigint,
    interval_type text,
    nextcall timestamp without time zone,
    lastcall timestamp without time zone,
    active boolean,
    priority bigint,
    listens boolean,
    failure_count bigint,
    last_error text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint,
    CONSTRAINT ir_cron_check_strictly_positive_interval CHECK ((interval_number > 0)),
    CONSTRAINT ir_cron_interval_in_bounds CHECK ((((interval_type = 'minutes'::text) AND ((interval_number <= 5256000) OR (interval_number IS NULL))) OR ((interval_type = 'hours'::text) AND ((interval_number <= 87600) OR (interval_number IS NULL))) OR ((interval_type = 'days'::text) AND ((interval_number <= 3650) OR (interval_number IS NULL))) OR ((interval_type = 'weeks'::text) AND ((interval_number <= 522) OR (interval_number IS NULL))) OR ((interval_type = 'months'::text) AND ((interval_number <= 120) OR (interval_number IS NULL)))))
);
COMMENT ON CONSTRAINT ir_cron_check_strictly_positive_interval ON ir_cron IS 'strata: CHECK ("interval_number" > 0)';
COMMENT ON CONSTRAINT ir_cron_interval_in_bounds ON ir_cron IS 'strata: CHECK ((("interval_type" = ''minutes'' AND ("interval_number" <= 5256000 OR "interval_number" IS NULL)) OR ("interval_type" = ''hours'' AND ("interval_number" <= 87600 OR "interval_number" IS NULL)) OR ("interval_type" = ''days'' AND ("interval_number" <= 3650 OR "interval_number" IS NULL)) OR ("interval_type" = ''weeks'' AND ("interval_number" <= 522 OR "interval_number" IS NULL)) OR ("interval_type" = ''months'' AND ("interval_number" <= 120 OR "interval_number" IS NULL))))';
CREATE SEQUENCE ir_cron_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_cron_id_seq OWNED BY ir_cron.id;
CREATE TABLE ir_cron_trigger (
    id bigint NOT NULL,
    cron_id bigint,
    call_at timestamp without time zone,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_cron_trigger_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_cron_trigger_id_seq OWNED BY ir_cron_trigger.id;
CREATE TABLE ir_deletion (
    id bigint NOT NULL,
    res_model text,
    job_id bigint,
    total_count bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_deletion_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_deletion_id_seq OWNED BY ir_deletion.id;
CREATE TABLE ir_deletion_record (
    id bigint NOT NULL,
    deletion_id bigint,
    res_id bigint
);
CREATE SEQUENCE ir_deletion_record_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_deletion_record_id_seq OWNED BY ir_deletion_record.id;
CREATE TABLE ir_filters (
    id bigint NOT NULL,
    name text,
    user_id bigint,
    domain text,
    context text,
    sort text,
    model_id text,
    is_default boolean,
    active boolean,
    company_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_filters_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_filters_id_seq OWNED BY ir_filters.id;
CREATE TABLE ir_filters_res_users_rel (
    filter_id bigint NOT NULL,
    user_id bigint NOT NULL
);
CREATE TABLE ir_job (
    id bigint NOT NULL,
    name text,
    user_id bigint,
    state text,
    done_count bigint,
    total_count bigint,
    problem text,
    settled boolean,
    nextcall timestamp without time zone,
    date_started timestamp without time zone,
    date_done timestamp without time zone,
    failures bigint,
    most_tries bigint,
    model_name text,
    method_name text,
    record_ids jsonb,
    given jsonb,
    companies jsonb,
    as_system boolean,
    lang text,
    listens boolean,
    cron_id bigint,
    result jsonb,
    saves_as_it_goes boolean,
    takes bigint,
    seen_at timestamp without time zone,
    stopping boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE ir_job_activity (
    id bigint NOT NULL,
    activity_type_id bigint,
    summary text,
    note text,
    date_deadline date,
    user_id bigint,
    res_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_job_activity_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_job_activity_id_seq OWNED BY ir_job_activity.id;
CREATE SEQUENCE ir_job_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_job_id_seq OWNED BY ir_job.id;
CREATE TABLE ir_mail_server (
    id bigint NOT NULL,
    name text,
    smtp_host text,
    smtp_port bigint,
    smtp_encryption text,
    smtp_user text,
    smtp_sealed text,
    provider_id bigint,
    permission_id bigint,
    smtp_certificate text,
    from_filter text,
    for_people boolean,
    sequence bigint,
    active boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint,
    CONSTRAINT ir_mail_server_check_port CHECK (((smtp_port > 0) AND ((smtp_port < 65536) OR (smtp_port IS NULL))))
);
COMMENT ON CONSTRAINT ir_mail_server_check_port ON ir_mail_server IS 'strata: CHECK ("smtp_port" > 0 AND ("smtp_port" < 65536 OR "smtp_port" IS NULL))';
CREATE SEQUENCE ir_mail_server_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_mail_server_id_seq OWNED BY ir_mail_server.id;
CREATE TABLE ir_model (
    id bigint NOT NULL,
    name text,
    model text,
    info text,
    transient boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE ir_model_access (
    id bigint NOT NULL,
    name text,
    active boolean,
    model_id bigint,
    group_id bigint,
    perm_read boolean,
    perm_write boolean,
    perm_create boolean,
    perm_unlink boolean,
    mode text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint,
    CONSTRAINT ir_model_access_allow_only_for_all CHECK (((group_id IS NOT NULL) OR (mode = 'allow'::text)))
);
COMMENT ON CONSTRAINT ir_model_access_allow_only_for_all ON ir_model_access IS 'strata: CHECK (("group_id" IS NOT NULL OR "mode" = ''allow''))';
CREATE SEQUENCE ir_model_access_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_model_access_id_seq OWNED BY ir_model_access.id;
CREATE TABLE ir_model_data (
    id bigint NOT NULL,
    name text,
    module text,
    model text,
    res_id bigint,
    noupdate boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_model_data_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_model_data_id_seq OWNED BY ir_model_data.id;
CREATE SEQUENCE ir_model_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_model_id_seq OWNED BY ir_model.id;
CREATE TABLE ir_module_module (
    id bigint NOT NULL,
    name text,
    shortdesc text,
    summary text,
    latest_version text,
    state text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_module_module_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_module_module_id_seq OWNED BY ir_module_module.id;
CREATE TABLE ir_notice (
    id bigint NOT NULL,
    kind text,
    key text,
    name text,
    times bigint,
    last_date timestamp without time zone,
    done boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE ir_notice_attachment_ids_rel (
    ir_notice_id bigint NOT NULL,
    ir_attachment_id bigint NOT NULL
);
CREATE TABLE ir_notice_follower_rel (
    res_id bigint NOT NULL,
    user_id bigint NOT NULL
);
CREATE SEQUENCE ir_notice_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_notice_id_seq OWNED BY ir_notice.id;
CREATE TABLE ir_notice_message (
    id bigint NOT NULL,
    kind text,
    body text,
    author_id bigint,
    from_name text,
    email_from text,
    partner_id bigint,
    earlier text,
    named jsonb,
    activity jsonb,
    edited_on timestamp without time zone,
    changed_field text,
    changes jsonb,
    res_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE ir_notice_message_attachment_ids_rel (
    ir_notice_message_id bigint CONSTRAINT ir_notice_message_attachment_ids__ir_notice_message_id_not_null NOT NULL,
    ir_attachment_id bigint NOT NULL
);
CREATE SEQUENCE ir_notice_message_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_notice_message_id_seq OWNED BY ir_notice_message.id;
CREATE TABLE ir_open_link (
    id bigint NOT NULL,
    key_hash text,
    res_model text,
    res_id bigint,
    until timestamp without time zone,
    answered timestamp without time zone,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_open_link_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_open_link_id_seq OWNED BY ir_open_link.id;
CREATE TABLE ir_printer (
    id bigint NOT NULL,
    name text,
    company_id bigint,
    station_user_id bigint,
    last_seen timestamp without time zone,
    active boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_printer_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_printer_id_seq OWNED BY ir_printer.id;
CREATE TABLE ir_printer_job (
    id bigint NOT NULL,
    printer_id bigint,
    name text,
    document_id bigint,
    station text,
    claimed_until timestamp without time zone,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_printer_job_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_printer_job_id_seq OWNED BY ir_printer_job.id;
CREATE TABLE ir_printer_res_users_rel (
    printer_id bigint NOT NULL,
    user_id bigint NOT NULL
);
CREATE TABLE ir_rule (
    id bigint NOT NULL,
    name text,
    active boolean,
    model_id bigint,
    domain_force text,
    perm_read boolean,
    perm_write boolean,
    perm_create boolean,
    perm_unlink boolean,
    global boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_rule_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_rule_id_seq OWNED BY ir_rule.id;
CREATE TABLE ir_sequence (
    id bigint NOT NULL,
    name text,
    code text,
    implementation text,
    active boolean,
    prefix text,
    suffix text,
    number_next bigint,
    number_increment bigint,
    padding bigint,
    company_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint,
    CONSTRAINT ir_sequence_padding_in_bounds CHECK ((((padding >= 0) OR (padding IS NULL)) AND ((padding <= 32) OR (padding IS NULL))))
);
COMMENT ON CONSTRAINT ir_sequence_padding_in_bounds ON ir_sequence IS 'strata: CHECK (("padding" >= 0 OR "padding" IS NULL) AND ("padding" <= 32 OR "padding" IS NULL))';
CREATE SEQUENCE ir_sequence_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_sequence_id_seq OWNED BY ir_sequence.id;
CREATE TABLE ir_setting (
    id bigint NOT NULL,
    key text,
    app text,
    level text,
    scope text,
    company_id bigint,
    user_id bigint,
    value text,
    secret_value text,
    is_secret boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_setting_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_setting_id_seq OWNED BY ir_setting.id;
CREATE TABLE ir_ui_menu (
    id bigint NOT NULL,
    name text,
    active boolean,
    sequence bigint,
    parent_id bigint,
    web_icon text,
    action text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE ir_ui_menu_group_rel (
    menu_id bigint NOT NULL,
    gid bigint NOT NULL
);
CREATE SEQUENCE ir_ui_menu_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_ui_menu_id_seq OWNED BY ir_ui_menu.id;
CREATE TABLE ir_ui_view (
    id bigint NOT NULL,
    name text,
    model text,
    key text,
    priority bigint,
    type text,
    arch_db text,
    inherit_id bigint,
    mode text,
    active boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE ir_ui_view_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE ir_ui_view_id_seq OWNED BY ir_ui_view.id;
CREATE TABLE loyalty_card (
    id bigint NOT NULL,
    partner_id bigint,
    points bigint,
    label text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE loyalty_card_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE loyalty_card_id_seq OWNED BY loyalty_card.id;
CREATE TABLE mail_activity_type (
    id bigint NOT NULL,
    name text,
    icon text,
    sequence bigint,
    delay_count bigint,
    active boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE mail_activity_type_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE mail_activity_type_id_seq OWNED BY mail_activity_type.id;
CREATE TABLE mail_alias (
    id bigint NOT NULL,
    alias_name text,
    alias_model text,
    company_id bigint,
    alias_defaults text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE mail_alias_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE mail_alias_id_seq OWNED BY mail_alias.id;
CREATE TABLE mail_mail (
    id bigint NOT NULL,
    res_model text,
    res_id bigint,
    message_id bigint,
    subject text,
    body text,
    page text,
    message_ref text,
    "references" text,
    takes bigint,
    reason text,
    to_stranger boolean,
    kind text,
    author_id bigint,
    partner_id bigint,
    user_id bigint,
    mailbox_id bigint,
    own boolean,
    from_name text,
    email_from text,
    reply_to text,
    to_name text,
    email_to text,
    state text,
    send_at timestamp without time zone,
    tries bigint,
    failure_reason text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE mail_mail_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE mail_mail_id_seq OWNED BY mail_mail.id;
CREATE TABLE mail_mailbox (
    id bigint NOT NULL,
    user_id bigint,
    server_id bigint,
    email text,
    login text,
    sealed text,
    permission_id bigint,
    problem text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE mail_mailbox_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE mail_mailbox_id_seq OWNED BY mail_mailbox.id;
CREATE TABLE mail_notification (
    id bigint NOT NULL,
    user_id bigint,
    res_model text,
    res_id bigint,
    message_id bigint,
    reason text,
    author_id bigint,
    is_read boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE mail_notification_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE mail_notification_id_seq OWNED BY mail_notification.id;
CREATE TABLE mail_permission (
    id bigint NOT NULL,
    provider_id bigint,
    user_id bigint,
    login text,
    res_model text,
    res_id bigint,
    asked text,
    verifier text,
    access text,
    until timestamp without time zone,
    refresh text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE mail_permission_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE mail_permission_id_seq OWNED BY mail_permission.id;
CREATE TABLE mail_provider (
    id bigint NOT NULL,
    name text,
    client_id text,
    sealed text,
    steps text,
    authorize_url text,
    token_url text,
    scopes text,
    extra text,
    smtp_host text,
    smtp_encryption text,
    imap_host text,
    certificate text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE mail_provider_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE mail_provider_id_seq OWNED BY mail_provider.id;
CREATE TABLE mail_received (
    id bigint NOT NULL,
    subject text,
    from_name text,
    email_from text,
    email_to text,
    body text,
    earlier text,
    state text,
    reason text,
    automatic boolean,
    sorter_id bigint,
    target_id text,
    new_kind text,
    message_ref text,
    res_model text,
    res_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE mail_received_attachment_ids_rel (
    mail_received_id bigint NOT NULL,
    ir_attachment_id bigint NOT NULL
);
CREATE SEQUENCE mail_received_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE mail_received_id_seq OWNED BY mail_received.id;
CREATE TABLE mail_template (
    id bigint NOT NULL,
    name text,
    model text,
    subject text,
    body text,
    active boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE mail_template_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE mail_template_id_seq OWNED BY mail_template.id;
CREATE TABLE mail_template_other (
    id bigint NOT NULL,
    template_id bigint,
    lang text,
    subject text,
    body text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE mail_template_other_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE mail_template_other_id_seq OWNED BY mail_template_other.id;
CREATE TABLE project_project (
    id bigint NOT NULL,
    name text,
    description text,
    active boolean,
    sequence bigint,
    partner_id bigint,
    company_id bigint,
    user_id bigint,
    date_start date,
    date date,
    color bigint,
    privacy_visibility text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE project_project_activity (
    id bigint NOT NULL,
    activity_type_id bigint,
    summary text,
    note text,
    date_deadline date,
    user_id bigint,
    res_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE project_project_activity_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE project_project_activity_id_seq OWNED BY project_project_activity.id;
CREATE TABLE project_project_attachment_ids_rel (
    project_project_id bigint NOT NULL,
    ir_attachment_id bigint NOT NULL
);
CREATE TABLE project_project_follower_rel (
    res_id bigint NOT NULL,
    user_id bigint NOT NULL
);
CREATE SEQUENCE project_project_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE project_project_id_seq OWNED BY project_project.id;
CREATE TABLE project_project_message (
    id bigint NOT NULL,
    kind text,
    body text,
    author_id bigint,
    from_name text,
    email_from text,
    partner_id bigint,
    earlier text,
    named jsonb,
    activity jsonb,
    edited_on timestamp without time zone,
    changed_field text,
    changes jsonb,
    res_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE project_project_message_attachment_ids_rel (
    project_project_message_id bigint CONSTRAINT project_project_message_att_project_project_message_id_not_null NOT NULL,
    ir_attachment_id bigint CONSTRAINT project_project_message_attachment_id_ir_attachment_id_not_null NOT NULL
);
CREATE SEQUENCE project_project_message_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE project_project_message_id_seq OWNED BY project_project_message.id;
CREATE TABLE project_project_project_tags_rel (
    project_project_id bigint NOT NULL,
    project_tags_id bigint NOT NULL
);
CREATE TABLE project_project_project_task_type_rel (
    project_task_type_id bigint CONSTRAINT project_project_project_task_type_project_task_type_id_not_null NOT NULL,
    project_project_id bigint CONSTRAINT project_project_project_task_type_r_project_project_id_not_null NOT NULL
);
CREATE TABLE project_project_res_users_rel (
    project_project_id bigint NOT NULL,
    res_users_id bigint NOT NULL
);
CREATE TABLE project_tags (
    id bigint NOT NULL,
    name text,
    color bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE project_tags_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE project_tags_id_seq OWNED BY project_tags.id;
CREATE TABLE project_tags_project_task_rel (
    project_task_id bigint NOT NULL,
    project_tags_id bigint NOT NULL
);
CREATE TABLE project_task (
    id bigint NOT NULL,
    name text,
    description text,
    active boolean,
    sequence bigint,
    priority text,
    project_id bigint,
    company_id bigint,
    stage_id bigint,
    state text,
    displayed_image_id bigint,
    partner_id bigint,
    about_id text,
    planned_date_begin timestamp without time zone,
    date_deadline timestamp without time zone,
    date_end timestamp without time zone,
    allocated_hours double precision,
    color bigint,
    parent_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE project_task_activity (
    id bigint NOT NULL,
    activity_type_id bigint,
    summary text,
    note text,
    date_deadline date,
    user_id bigint,
    res_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE project_task_activity_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE project_task_activity_id_seq OWNED BY project_task_activity.id;
CREATE TABLE project_task_attachment_ids_rel (
    project_task_id bigint NOT NULL,
    ir_attachment_id bigint NOT NULL
);
CREATE TABLE project_task_follower_rel (
    res_id bigint NOT NULL,
    user_id bigint NOT NULL
);
CREATE SEQUENCE project_task_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE project_task_id_seq OWNED BY project_task.id;
CREATE TABLE project_task_message (
    id bigint NOT NULL,
    kind text,
    body text,
    author_id bigint,
    from_name text,
    email_from text,
    partner_id bigint,
    earlier text,
    named jsonb,
    activity jsonb,
    edited_on timestamp without time zone,
    changed_field text,
    changes jsonb,
    res_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE project_task_message_attachment_ids_rel (
    project_task_message_id bigint CONSTRAINT project_task_message_attachmen_project_task_message_id_not_null NOT NULL,
    ir_attachment_id bigint CONSTRAINT project_task_message_attachment_ids_r_ir_attachment_id_not_null NOT NULL
);
CREATE SEQUENCE project_task_message_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE project_task_message_id_seq OWNED BY project_task_message.id;
CREATE TABLE project_task_res_users_rel (
    project_task_id bigint NOT NULL,
    res_users_id bigint NOT NULL
);
CREATE TABLE project_task_type (
    id bigint NOT NULL,
    name text,
    sequence bigint,
    fold boolean,
    active boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE project_task_type_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE project_task_type_id_seq OWNED BY project_task_type.id;
CREATE TABLE rel_server_actions (
    server_id bigint NOT NULL,
    action_id bigint NOT NULL
);
CREATE TABLE res_company (
    id bigint NOT NULL,
    name text,
    active boolean,
    sequence bigint,
    parent_id bigint,
    currency_id bigint,
    partner_id bigint,
    logo bigint,
    report_look text,
    primary_color text,
    secondary_color text,
    font text,
    paper_format text,
    paper_width numeric,
    paper_height numeric,
    report_header text,
    report_footer text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint,
    resource_calendar_id bigint,
    CONSTRAINT res_company_paper_size CHECK (((paper_format <> 'custom'::text) OR ((paper_width <> (0)::numeric) AND (paper_width IS NOT NULL) AND (paper_height <> (0)::numeric) AND (paper_height IS NOT NULL) AND (paper_width >= (50)::numeric) AND ((paper_width <= (1200)::numeric) OR (paper_width IS NULL)) AND (paper_height >= (50)::numeric) AND ((paper_height <= (1200)::numeric) OR (paper_height IS NULL)))))
);
COMMENT ON CONSTRAINT res_company_paper_size ON res_company IS 'strata: CHECK (("paper_format" <> ''custom'' OR ("paper_width" <> 0 AND "paper_width" IS NOT NULL AND "paper_height" <> 0 AND "paper_height" IS NOT NULL AND "paper_width" >= 50 AND ("paper_width" <= 1200 OR "paper_width" IS NULL) AND "paper_height" >= 50 AND ("paper_height" <= 1200 OR "paper_height" IS NULL))))';
CREATE TABLE res_company_background (
    id bigint NOT NULL,
    name text,
    sequence bigint,
    company_id bigint,
    image bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE res_company_background_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_company_background_id_seq OWNED BY res_company_background.id;
CREATE SEQUENCE res_company_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_company_id_seq OWNED BY res_company.id;
CREATE TABLE res_company_users_rel (
    cid bigint NOT NULL,
    user_id bigint NOT NULL
);
CREATE TABLE res_country (
    id bigint NOT NULL,
    name text,
    code text,
    zip_place text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE res_country_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_country_id_seq OWNED BY res_country.id;
CREATE TABLE res_country_state (
    id bigint NOT NULL,
    country_id bigint,
    name text,
    code text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE res_country_state_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_country_state_id_seq OWNED BY res_country_state.id;
CREATE TABLE res_currency (
    id bigint NOT NULL,
    name text,
    full_name text,
    symbol text,
    rounding numeric,
    decimal_places bigint,
    active boolean,
    "position" text,
    currency_unit_label text,
    currency_subunit_label text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint,
    CONSTRAINT res_currency_rounding_gt_zero CHECK ((rounding > (0)::numeric))
);
COMMENT ON CONSTRAINT res_currency_rounding_gt_zero ON res_currency IS 'strata: CHECK ("rounding" > 0)';
CREATE SEQUENCE res_currency_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_currency_id_seq OWNED BY res_currency.id;
CREATE TABLE res_currency_rate (
    id bigint NOT NULL,
    name date,
    rate double precision,
    currency_id bigint,
    company_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint,
    CONSTRAINT res_currency_rate_currency_rate_check CHECK ((rate > (0)::double precision))
);
COMMENT ON CONSTRAINT res_currency_rate_currency_rate_check ON res_currency_rate IS 'strata: CHECK ("rate" > 0)';
CREATE SEQUENCE res_currency_rate_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_currency_rate_id_seq OWNED BY res_currency_rate.id;
CREATE TABLE res_groups (
    id bigint NOT NULL,
    name text,
    full_name text,
    comment text,
    share boolean,
    sequence bigint,
    session_days bigint,
    privilege_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint,
    CONSTRAINT res_groups_session_days_in_bounds CHECK ((((session_days >= 0) OR (session_days IS NULL)) AND ((session_days <= 3650) OR (session_days IS NULL))))
);
COMMENT ON CONSTRAINT res_groups_session_days_in_bounds ON res_groups IS 'strata: CHECK (("session_days" >= 0 OR "session_days" IS NULL) AND ("session_days" <= 3650 OR "session_days" IS NULL))';
CREATE SEQUENCE res_groups_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_groups_id_seq OWNED BY res_groups.id;
CREATE TABLE res_groups_implied_rel (
    gid bigint NOT NULL,
    hid bigint NOT NULL
);
CREATE TABLE res_groups_limit (
    id bigint NOT NULL,
    user_id bigint,
    group_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE res_groups_limit_company_rel (
    limit_id bigint NOT NULL,
    company_id bigint NOT NULL
);
CREATE SEQUENCE res_groups_limit_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_groups_limit_id_seq OWNED BY res_groups_limit.id;
CREATE TABLE res_groups_privilege (
    id bigint NOT NULL,
    name text,
    description text,
    sequence bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE res_groups_privilege_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_groups_privilege_id_seq OWNED BY res_groups_privilege.id;
CREATE TABLE res_groups_users_rel (
    uid bigint NOT NULL,
    gid bigint NOT NULL
);
CREATE TABLE res_partner (
    id bigint NOT NULL,
    name text,
    type text,
    email text,
    phone text,
    street text,
    street2 text,
    zip text,
    city text,
    state_id bigint,
    country_id bigint,
    vat text,
    image_1920 bigint,
    lang text,
    active boolean,
    parent_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint,
    kind text,
    credit_limit double precision,
    CONSTRAINT res_partner_check_name CHECK (((type <> 'contact'::text) OR ((name <> ''::text) AND (name IS NOT NULL))))
);
COMMENT ON CONSTRAINT res_partner_check_name ON res_partner IS 'strata: CHECK (("type" <> ''contact'' OR ("name" <> '''' AND "name" IS NOT NULL)))';
CREATE TABLE res_partner_activity (
    id bigint NOT NULL,
    activity_type_id bigint,
    summary text,
    note text,
    date_deadline date,
    user_id bigint,
    res_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE res_partner_activity_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_partner_activity_id_seq OWNED BY res_partner_activity.id;
CREATE TABLE res_partner_attachment_ids_rel (
    res_partner_id bigint NOT NULL,
    ir_attachment_id bigint NOT NULL
);
CREATE TABLE res_partner_company_rel (
    partner_id bigint NOT NULL,
    company_id bigint NOT NULL
);
CREATE TABLE res_partner_follower_rel (
    res_id bigint NOT NULL,
    user_id bigint NOT NULL
);
CREATE SEQUENCE res_partner_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_partner_id_seq OWNED BY res_partner.id;
CREATE TABLE res_partner_message (
    id bigint NOT NULL,
    kind text,
    body text,
    author_id bigint,
    from_name text,
    email_from text,
    partner_id bigint,
    earlier text,
    named jsonb,
    activity jsonb,
    edited_on timestamp without time zone,
    changed_field text,
    changes jsonb,
    res_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE res_partner_message_attachment_ids_rel (
    res_partner_message_id bigint CONSTRAINT res_partner_message_attachment__res_partner_message_id_not_null NOT NULL,
    ir_attachment_id bigint CONSTRAINT res_partner_message_attachment_ids_re_ir_attachment_id_not_null NOT NULL
);
CREATE SEQUENCE res_partner_message_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_partner_message_id_seq OWNED BY res_partner_message.id;
CREATE TABLE res_partner_res_partner_tag_rel (
    res_partner_id bigint NOT NULL,
    res_partner_tag_id bigint NOT NULL
);
CREATE TABLE res_partner_tag (
    id bigint NOT NULL,
    name text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE res_partner_tag_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_partner_tag_id_seq OWNED BY res_partner_tag.id;
CREATE TABLE res_users (
    id bigint NOT NULL,
    partner_id bigint,
    login text,
    password text,
    active boolean,
    company_id bigint,
    all_companies boolean,
    share boolean,
    must_change_password boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE res_users_agent (
    id bigint NOT NULL,
    name text,
    user_id bigint,
    index text,
    key_hash text,
    expiration_date timestamp without time zone,
    stopped timestamp without time zone,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE res_users_agent_app (
    id bigint NOT NULL,
    agent_id bigint,
    app text,
    may_look boolean,
    may_change boolean,
    may_delete boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE res_users_agent_app_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_users_agent_app_id_seq OWNED BY res_users_agent_app.id;
CREATE TABLE res_users_agent_deed (
    id bigint NOT NULL,
    agent_id bigint,
    tool text,
    model text,
    record_ids text,
    fields text,
    records bigint,
    times bigint,
    changed boolean,
    refused boolean,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE res_users_agent_deed_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_users_agent_deed_id_seq OWNED BY res_users_agent_deed.id;
CREATE SEQUENCE res_users_agent_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_users_agent_id_seq OWNED BY res_users_agent.id;
CREATE TABLE res_users_apikeys (
    id bigint NOT NULL,
    name text,
    user_id bigint,
    scope text,
    index text,
    key text,
    expiration_date timestamp without time zone,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE res_users_apikeys_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_users_apikeys_id_seq OWNED BY res_users_apikeys.id;
CREATE TABLE res_users_history (
    id bigint NOT NULL,
    user_id bigint,
    by_id bigint,
    what text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE res_users_history_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_users_history_id_seq OWNED BY res_users_history.id;
CREATE SEQUENCE res_users_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_users_id_seq OWNED BY res_users.id;
CREATE TABLE res_users_passkey (
    id bigint NOT NULL,
    name text,
    user_id bigint,
    credential_id text,
    public_key text,
    host text,
    sign_count bigint,
    last_used timestamp without time zone,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE res_users_passkey_answered (
    id bigint NOT NULL,
    question text,
    ends bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE res_users_passkey_answered_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_users_passkey_answered_id_seq OWNED BY res_users_passkey_answered.id;
CREATE SEQUENCE res_users_passkey_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_users_passkey_id_seq OWNED BY res_users_passkey.id;
CREATE TABLE res_users_password_link (
    id bigint NOT NULL,
    user_id bigint,
    key_hash text,
    kind text,
    expires timestamp without time zone,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE res_users_password_link_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_users_password_link_id_seq OWNED BY res_users_password_link.id;
CREATE TABLE res_users_session (
    id bigint NOT NULL,
    user_id bigint,
    device_id bigint,
    token_hash text,
    kind text,
    last_seen timestamp without time zone,
    expires timestamp without time zone,
    browser text,
    system text,
    address text,
    trusted_until timestamp without time zone,
    passkey_id bigint,
    companies jsonb,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE res_users_session_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_users_session_id_seq OWNED BY res_users_session.id;
CREATE TABLE res_users_twofactor (
    id bigint NOT NULL,
    user_id bigint,
    secret text,
    waiting_secret text,
    waiting_since timestamp without time zone,
    waiting_wrong bigint,
    last_step bigint,
    wrong_codes bigint,
    wrong_at timestamp without time zone,
    backup_codes jsonb,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE res_users_twofactor_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE res_users_twofactor_id_seq OWNED BY res_users_twofactor.id;
CREATE TABLE resource_calendar (
    id bigint NOT NULL,
    name text,
    active boolean,
    company_id bigint,
    tz text,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE resource_calendar_attendance (
    id bigint NOT NULL,
    calendar_id bigint,
    dayofweek text,
    hour_from double precision,
    hour_to double precision,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint,
    CONSTRAINT resource_calendar_attendance_check_hours CHECK ((((hour_from >= (0)::double precision) OR (hour_from IS NULL)) AND ((hour_from < (24)::double precision) OR (hour_from IS NULL)) AND (hour_to > (0)::double precision) AND ((hour_to <= (24)::double precision) OR (hour_to IS NULL))))
);
COMMENT ON CONSTRAINT resource_calendar_attendance_check_hours ON resource_calendar_attendance IS 'strata: CHECK (("hour_from" >= 0 OR "hour_from" IS NULL) AND ("hour_from" < 24 OR "hour_from" IS NULL) AND "hour_to" > 0 AND ("hour_to" <= 24 OR "hour_to" IS NULL))';
CREATE SEQUENCE resource_calendar_attendance_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE resource_calendar_attendance_id_seq OWNED BY resource_calendar_attendance.id;
CREATE SEQUENCE resource_calendar_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE resource_calendar_id_seq OWNED BY resource_calendar.id;
CREATE TABLE resource_calendar_leaves (
    id bigint NOT NULL,
    name text,
    calendar_id bigint,
    date_from timestamp without time zone,
    date_to timestamp without time zone,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE resource_calendar_leaves_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE resource_calendar_leaves_id_seq OWNED BY resource_calendar_leaves.id;
CREATE TABLE rule_group_forbid_rel (
    group_id bigint NOT NULL,
    rule_group_id bigint NOT NULL
);
CREATE TABLE rule_group_rel (
    group_id bigint NOT NULL,
    rule_group_id bigint NOT NULL
);
CREATE TABLE rule_group_remove_rel (
    group_id bigint NOT NULL,
    rule_group_id bigint NOT NULL
);
CREATE TABLE sale_order (
    id bigint NOT NULL,
    name text,
    partner_id bigint,
    date_order timestamp without time zone,
    validity_date date,
    note text,
    amount double precision,
    state text,
    total_amount double precision,
    user_id bigint,
    company_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE sale_order_activity (
    id bigint NOT NULL,
    activity_type_id bigint,
    summary text,
    note text,
    date_deadline date,
    user_id bigint,
    res_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE sale_order_activity_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE sale_order_activity_id_seq OWNED BY sale_order_activity.id;
CREATE TABLE sale_order_attachment_ids_rel (
    sale_order_id bigint NOT NULL,
    ir_attachment_id bigint NOT NULL
);
CREATE TABLE sale_order_follower_rel (
    res_id bigint NOT NULL,
    user_id bigint NOT NULL
);
CREATE SEQUENCE sale_order_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE sale_order_id_seq OWNED BY sale_order.id;
CREATE TABLE sale_order_line (
    id bigint NOT NULL,
    name text,
    order_id bigint,
    price double precision,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE SEQUENCE sale_order_line_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE sale_order_line_id_seq OWNED BY sale_order_line.id;
CREATE TABLE sale_order_message (
    id bigint NOT NULL,
    kind text,
    body text,
    author_id bigint,
    from_name text,
    email_from text,
    partner_id bigint,
    earlier text,
    named jsonb,
    activity jsonb,
    edited_on timestamp without time zone,
    changed_field text,
    changes jsonb,
    res_id bigint,
    create_date timestamp without time zone,
    write_date timestamp without time zone,
    create_uid bigint,
    write_uid bigint
);
CREATE TABLE sale_order_message_attachment_ids_rel (
    sale_order_message_id bigint CONSTRAINT sale_order_message_attachment_id_sale_order_message_id_not_null NOT NULL,
    ir_attachment_id bigint NOT NULL
);
CREATE SEQUENCE sale_order_message_id_seq
    START WITH 1
    INCREMENT BY 1
    NO MINVALUE
    NO MAXVALUE
    CACHE 1;
ALTER SEQUENCE sale_order_message_id_seq OWNED BY sale_order_message.id;
CREATE TABLE strata_app (
    name text NOT NULL
);
CREATE TABLE strata_change (
    transaction bigint NOT NULL
);
CREATE SEQUENCE strata_counter_fd7c3e7541e8f1f6_1
    START WITH 0
    INCREMENT BY 1
    MINVALUE 0
    NO MAXVALUE
    CACHE 1;
CREATE TABLE strata_moved_column (
    table_name text NOT NULL,
    from_column text NOT NULL,
    to_column text NOT NULL
);
CREATE TABLE strata_secret (
    name text NOT NULL,
    value text NOT NULL
);
CREATE TABLE task_dependencies_rel (
    task_id bigint NOT NULL,
    depends_on_id bigint NOT NULL
);
ALTER TABLE ONLY fetchmail_server ALTER COLUMN id SET DEFAULT nextval('fetchmail_server_id_seq'::regclass);
ALTER TABLE ONLY helpdesk_sla ALTER COLUMN id SET DEFAULT nextval('helpdesk_sla_id_seq'::regclass);
ALTER TABLE ONLY helpdesk_sla_status ALTER COLUMN id SET DEFAULT nextval('helpdesk_sla_status_id_seq'::regclass);
ALTER TABLE ONLY helpdesk_stage ALTER COLUMN id SET DEFAULT nextval('helpdesk_stage_id_seq'::regclass);
ALTER TABLE ONLY helpdesk_tag ALTER COLUMN id SET DEFAULT nextval('helpdesk_tag_id_seq'::regclass);
ALTER TABLE ONLY helpdesk_tag_assignment ALTER COLUMN id SET DEFAULT nextval('helpdesk_tag_assignment_id_seq'::regclass);
ALTER TABLE ONLY helpdesk_team ALTER COLUMN id SET DEFAULT nextval('helpdesk_team_id_seq'::regclass);
ALTER TABLE ONLY helpdesk_team_message ALTER COLUMN id SET DEFAULT nextval('helpdesk_team_message_id_seq'::regclass);
ALTER TABLE ONLY helpdesk_ticket ALTER COLUMN id SET DEFAULT nextval('helpdesk_ticket_id_seq'::regclass);
ALTER TABLE ONLY helpdesk_ticket_activity ALTER COLUMN id SET DEFAULT nextval('helpdesk_ticket_activity_id_seq'::regclass);
ALTER TABLE ONLY helpdesk_ticket_message ALTER COLUMN id SET DEFAULT nextval('helpdesk_ticket_message_id_seq'::regclass);
ALTER TABLE ONLY ir_acme_account ALTER COLUMN id SET DEFAULT nextval('ir_acme_account_id_seq'::regclass);
ALTER TABLE ONLY ir_acme_challenge ALTER COLUMN id SET DEFAULT nextval('ir_acme_challenge_id_seq'::regclass);
ALTER TABLE ONLY ir_act_client ALTER COLUMN id SET DEFAULT nextval('ir_act_client_id_seq'::regclass);
ALTER TABLE ONLY ir_act_server ALTER COLUMN id SET DEFAULT nextval('ir_act_server_id_seq'::regclass);
ALTER TABLE ONLY ir_act_url ALTER COLUMN id SET DEFAULT nextval('ir_act_url_id_seq'::regclass);
ALTER TABLE ONLY ir_act_window ALTER COLUMN id SET DEFAULT nextval('ir_act_window_id_seq'::regclass);
ALTER TABLE ONLY ir_attachment ALTER COLUMN id SET DEFAULT nextval('ir_attachment_id_seq'::regclass);
ALTER TABLE ONLY ir_attachment_going ALTER COLUMN id SET DEFAULT nextval('ir_attachment_going_id_seq'::regclass);
ALTER TABLE ONLY ir_certificate ALTER COLUMN id SET DEFAULT nextval('ir_certificate_id_seq'::regclass);
ALTER TABLE ONLY ir_config_parameter ALTER COLUMN id SET DEFAULT nextval('ir_config_parameter_id_seq'::regclass);
ALTER TABLE ONLY ir_cron ALTER COLUMN id SET DEFAULT nextval('ir_cron_id_seq'::regclass);
ALTER TABLE ONLY ir_cron_trigger ALTER COLUMN id SET DEFAULT nextval('ir_cron_trigger_id_seq'::regclass);
ALTER TABLE ONLY ir_deletion ALTER COLUMN id SET DEFAULT nextval('ir_deletion_id_seq'::regclass);
ALTER TABLE ONLY ir_deletion_record ALTER COLUMN id SET DEFAULT nextval('ir_deletion_record_id_seq'::regclass);
ALTER TABLE ONLY ir_filters ALTER COLUMN id SET DEFAULT nextval('ir_filters_id_seq'::regclass);
ALTER TABLE ONLY ir_job ALTER COLUMN id SET DEFAULT nextval('ir_job_id_seq'::regclass);
ALTER TABLE ONLY ir_job_activity ALTER COLUMN id SET DEFAULT nextval('ir_job_activity_id_seq'::regclass);
ALTER TABLE ONLY ir_mail_server ALTER COLUMN id SET DEFAULT nextval('ir_mail_server_id_seq'::regclass);
ALTER TABLE ONLY ir_model ALTER COLUMN id SET DEFAULT nextval('ir_model_id_seq'::regclass);
ALTER TABLE ONLY ir_model_access ALTER COLUMN id SET DEFAULT nextval('ir_model_access_id_seq'::regclass);
ALTER TABLE ONLY ir_model_data ALTER COLUMN id SET DEFAULT nextval('ir_model_data_id_seq'::regclass);
ALTER TABLE ONLY ir_module_module ALTER COLUMN id SET DEFAULT nextval('ir_module_module_id_seq'::regclass);
ALTER TABLE ONLY ir_notice ALTER COLUMN id SET DEFAULT nextval('ir_notice_id_seq'::regclass);
ALTER TABLE ONLY ir_notice_message ALTER COLUMN id SET DEFAULT nextval('ir_notice_message_id_seq'::regclass);
ALTER TABLE ONLY ir_open_link ALTER COLUMN id SET DEFAULT nextval('ir_open_link_id_seq'::regclass);
ALTER TABLE ONLY ir_printer ALTER COLUMN id SET DEFAULT nextval('ir_printer_id_seq'::regclass);
ALTER TABLE ONLY ir_printer_job ALTER COLUMN id SET DEFAULT nextval('ir_printer_job_id_seq'::regclass);
ALTER TABLE ONLY ir_rule ALTER COLUMN id SET DEFAULT nextval('ir_rule_id_seq'::regclass);
ALTER TABLE ONLY ir_sequence ALTER COLUMN id SET DEFAULT nextval('ir_sequence_id_seq'::regclass);
ALTER TABLE ONLY ir_setting ALTER COLUMN id SET DEFAULT nextval('ir_setting_id_seq'::regclass);
ALTER TABLE ONLY ir_ui_menu ALTER COLUMN id SET DEFAULT nextval('ir_ui_menu_id_seq'::regclass);
ALTER TABLE ONLY ir_ui_view ALTER COLUMN id SET DEFAULT nextval('ir_ui_view_id_seq'::regclass);
ALTER TABLE ONLY loyalty_card ALTER COLUMN id SET DEFAULT nextval('loyalty_card_id_seq'::regclass);
ALTER TABLE ONLY mail_activity_type ALTER COLUMN id SET DEFAULT nextval('mail_activity_type_id_seq'::regclass);
ALTER TABLE ONLY mail_alias ALTER COLUMN id SET DEFAULT nextval('mail_alias_id_seq'::regclass);
ALTER TABLE ONLY mail_mail ALTER COLUMN id SET DEFAULT nextval('mail_mail_id_seq'::regclass);
ALTER TABLE ONLY mail_mailbox ALTER COLUMN id SET DEFAULT nextval('mail_mailbox_id_seq'::regclass);
ALTER TABLE ONLY mail_notification ALTER COLUMN id SET DEFAULT nextval('mail_notification_id_seq'::regclass);
ALTER TABLE ONLY mail_permission ALTER COLUMN id SET DEFAULT nextval('mail_permission_id_seq'::regclass);
ALTER TABLE ONLY mail_provider ALTER COLUMN id SET DEFAULT nextval('mail_provider_id_seq'::regclass);
ALTER TABLE ONLY mail_received ALTER COLUMN id SET DEFAULT nextval('mail_received_id_seq'::regclass);
ALTER TABLE ONLY mail_template ALTER COLUMN id SET DEFAULT nextval('mail_template_id_seq'::regclass);
ALTER TABLE ONLY mail_template_other ALTER COLUMN id SET DEFAULT nextval('mail_template_other_id_seq'::regclass);
ALTER TABLE ONLY project_project ALTER COLUMN id SET DEFAULT nextval('project_project_id_seq'::regclass);
ALTER TABLE ONLY project_project_activity ALTER COLUMN id SET DEFAULT nextval('project_project_activity_id_seq'::regclass);
ALTER TABLE ONLY project_project_message ALTER COLUMN id SET DEFAULT nextval('project_project_message_id_seq'::regclass);
ALTER TABLE ONLY project_tags ALTER COLUMN id SET DEFAULT nextval('project_tags_id_seq'::regclass);
ALTER TABLE ONLY project_task ALTER COLUMN id SET DEFAULT nextval('project_task_id_seq'::regclass);
ALTER TABLE ONLY project_task_activity ALTER COLUMN id SET DEFAULT nextval('project_task_activity_id_seq'::regclass);
ALTER TABLE ONLY project_task_message ALTER COLUMN id SET DEFAULT nextval('project_task_message_id_seq'::regclass);
ALTER TABLE ONLY project_task_type ALTER COLUMN id SET DEFAULT nextval('project_task_type_id_seq'::regclass);
ALTER TABLE ONLY res_company ALTER COLUMN id SET DEFAULT nextval('res_company_id_seq'::regclass);
ALTER TABLE ONLY res_company_background ALTER COLUMN id SET DEFAULT nextval('res_company_background_id_seq'::regclass);
ALTER TABLE ONLY res_country ALTER COLUMN id SET DEFAULT nextval('res_country_id_seq'::regclass);
ALTER TABLE ONLY res_country_state ALTER COLUMN id SET DEFAULT nextval('res_country_state_id_seq'::regclass);
ALTER TABLE ONLY res_currency ALTER COLUMN id SET DEFAULT nextval('res_currency_id_seq'::regclass);
ALTER TABLE ONLY res_currency_rate ALTER COLUMN id SET DEFAULT nextval('res_currency_rate_id_seq'::regclass);
ALTER TABLE ONLY res_groups ALTER COLUMN id SET DEFAULT nextval('res_groups_id_seq'::regclass);
ALTER TABLE ONLY res_groups_limit ALTER COLUMN id SET DEFAULT nextval('res_groups_limit_id_seq'::regclass);
ALTER TABLE ONLY res_groups_privilege ALTER COLUMN id SET DEFAULT nextval('res_groups_privilege_id_seq'::regclass);
ALTER TABLE ONLY res_partner ALTER COLUMN id SET DEFAULT nextval('res_partner_id_seq'::regclass);
ALTER TABLE ONLY res_partner_activity ALTER COLUMN id SET DEFAULT nextval('res_partner_activity_id_seq'::regclass);
ALTER TABLE ONLY res_partner_message ALTER COLUMN id SET DEFAULT nextval('res_partner_message_id_seq'::regclass);
ALTER TABLE ONLY res_partner_tag ALTER COLUMN id SET DEFAULT nextval('res_partner_tag_id_seq'::regclass);
ALTER TABLE ONLY res_users ALTER COLUMN id SET DEFAULT nextval('res_users_id_seq'::regclass);
ALTER TABLE ONLY res_users_agent ALTER COLUMN id SET DEFAULT nextval('res_users_agent_id_seq'::regclass);
ALTER TABLE ONLY res_users_agent_app ALTER COLUMN id SET DEFAULT nextval('res_users_agent_app_id_seq'::regclass);
ALTER TABLE ONLY res_users_agent_deed ALTER COLUMN id SET DEFAULT nextval('res_users_agent_deed_id_seq'::regclass);
ALTER TABLE ONLY res_users_apikeys ALTER COLUMN id SET DEFAULT nextval('res_users_apikeys_id_seq'::regclass);
ALTER TABLE ONLY res_users_history ALTER COLUMN id SET DEFAULT nextval('res_users_history_id_seq'::regclass);
ALTER TABLE ONLY res_users_passkey ALTER COLUMN id SET DEFAULT nextval('res_users_passkey_id_seq'::regclass);
ALTER TABLE ONLY res_users_passkey_answered ALTER COLUMN id SET DEFAULT nextval('res_users_passkey_answered_id_seq'::regclass);
ALTER TABLE ONLY res_users_password_link ALTER COLUMN id SET DEFAULT nextval('res_users_password_link_id_seq'::regclass);
ALTER TABLE ONLY res_users_session ALTER COLUMN id SET DEFAULT nextval('res_users_session_id_seq'::regclass);
ALTER TABLE ONLY res_users_twofactor ALTER COLUMN id SET DEFAULT nextval('res_users_twofactor_id_seq'::regclass);
ALTER TABLE ONLY resource_calendar ALTER COLUMN id SET DEFAULT nextval('resource_calendar_id_seq'::regclass);
ALTER TABLE ONLY resource_calendar_attendance ALTER COLUMN id SET DEFAULT nextval('resource_calendar_attendance_id_seq'::regclass);
ALTER TABLE ONLY resource_calendar_leaves ALTER COLUMN id SET DEFAULT nextval('resource_calendar_leaves_id_seq'::regclass);
ALTER TABLE ONLY sale_order ALTER COLUMN id SET DEFAULT nextval('sale_order_id_seq'::regclass);
ALTER TABLE ONLY sale_order_activity ALTER COLUMN id SET DEFAULT nextval('sale_order_activity_id_seq'::regclass);
ALTER TABLE ONLY sale_order_line ALTER COLUMN id SET DEFAULT nextval('sale_order_line_id_seq'::regclass);
ALTER TABLE ONLY sale_order_message ALTER COLUMN id SET DEFAULT nextval('sale_order_message_id_seq'::regclass);
INSERT INTO helpdesk_stage VALUES
	(1, 'New', 0, false, true, 1, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(2, 'In Progress', 1, false, true, NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(3, 'On Hold', 2, false, true, NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(4, 'Solved', 3, true, true, 2, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(5, 'Cancelled', 4, true, true, NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO helpdesk_stage_helpdesk_team_rel VALUES
	(1, 1),
	(2, 1),
	(3, 1),
	(4, 1),
	(5, 1);
INSERT INTO helpdesk_team VALUES
	(1, 'Customer Care', NULL, true, 10, 0, 1, 'internal', false, 'balanced', NULL, NULL, 1, false, true, false, 7, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO helpdesk_ticket VALUES
	(1, 'The door squeaks', '00001', NULL, true, 1, 1, NULL, 1, '1', 0, 6, 'Ada Example', 'ada@house.example', '2026-12-24 01:42:38.250294', NULL, NULL, NULL, '2026-12-24 01:42:38.267809', NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, '2026-12-24 01:42:38.129165', '2026-12-24 01:42:38.129165', 2, 2);
INSERT INTO helpdesk_ticket_follower_rel VALUES
	(1, 2);
INSERT INTO ir_act_window VALUES
	(1, 'Settings', 'ir.actions.act_window', 'res.config.settings', 'form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(2, 'Users', 'ir.actions.act_window', 'res.users', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(3, 'Roles', 'ir.actions.act_window', 'res.groups', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(4, 'Companies', 'ir.actions.act_window', 'res.company', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(5, 'Background Jobs', 'ir.actions.act_window', 'ir.job', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(6, 'Home Screen Pictures', 'ir.actions.act_window', 'res.company.background', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(7, 'Printers', 'ir.actions.act_window', 'ir.printer', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(8, 'Documents to Print', 'ir.actions.act_window', 'ir.printer.job', 'list', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(9, 'Notices', 'ir.actions.act_window', 'ir.notice', 'list,form', NULL, NULL, NULL, '{''search_default_open'': 1}', NULL, 'current', 80, '<p>Nothing to see to. A job that fails for good, a scheduled action that misses its turn, a request the server cannot carry out and a certificate that ends soon are written down here.</p>', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(10, 'Countries', 'ir.actions.act_window', 'res.country', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(25, 'Mail Providers', 'ir.actions.act_window', 'mail.provider', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(26, 'Mail Servers', 'ir.actions.act_window', 'ir.mail_server', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(27, 'Emails', 'ir.actions.act_window', 'mail.mail', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(28, 'Incoming Mailboxes', 'ir.actions.act_window', 'fetchmail.server', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(29, 'Email Addresses', 'ir.actions.act_window', 'mail.alias', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(30, 'Emails to Sort', 'ir.actions.act_window', 'mail.received', 'list,form', NULL, NULL, NULL, '{''search_default_to_sort'': 1}', NULL, 'current', 80, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(31, 'Email Texts', 'ir.actions.act_window', 'mail.template', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(32, 'Contacts', 'ir.actions.act_window', 'res.partner', 'kanban,list,activity,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, '<p>No contacts yet. Create the first one.</p>', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(33, 'Contact Tags', 'ir.actions.act_window', 'res.partner.tag', 'list', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(34, 'Tasks', 'ir.actions.act_window', 'project.task', 'kanban,list,calendar,gantt,graph,pivot,activity,form', NULL, 54, '[(''project_id'', ''='', active_id)]', '{''default_project_id'': active_id}', NULL, 'current', 80, '<p>No tasks yet. Create one, or add a stage for tasks to go through.</p>', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(35, 'All Tasks', 'ir.actions.act_window', 'project.task', 'list,kanban,calendar,gantt,graph,pivot,activity,form', NULL, 54, NULL, '{''search_default_open_tasks'': 1}', NULL, 'current', 80, '<p>No tasks yet.</p>', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(36, 'My Tasks', 'ir.actions.act_window', 'project.task', 'kanban,list,calendar,gantt,graph,pivot,activity,form', NULL, 54, '[(''user_ids'', ''in'', uid)]', '{''search_default_open_tasks'': 1}', NULL, 'current', 80, '<p>Nothing is assigned to you.</p>', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(37, 'Projects', 'ir.actions.act_window', 'project.project', 'kanban,list,calendar,gantt,activity,form', NULL, 63, NULL, '{}', NULL, 'current', 80, '<p>No projects yet. Create one to organise its tasks.</p>', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(38, 'Task Stages', 'ir.actions.act_window', 'project.task.type', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, '<p>No stages yet.</p>', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(39, 'Tags', 'ir.actions.act_window', 'project.tags', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, '<p>No tags yet.</p>', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(40, 'Working Hours', 'ir.actions.act_window', 'resource.calendar', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, '<p>No working hours yet: every hour of every day counts.</p>', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(41, 'Tickets', 'ir.actions.act_window', 'helpdesk.ticket', 'kanban,list,calendar,graph,pivot,activity,form', NULL, 73, '[(''team_id'', ''='', active_id)]', '{''default_team_id'': active_id}', NULL, 'current', 80, '<p>No tickets yet. Create one, or give the team an address customers can write to.</p>', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(42, 'My Tickets', 'ir.actions.act_window', 'helpdesk.ticket', 'kanban,list,calendar,graph,pivot,activity,form', NULL, 73, '[(''user_id'', ''='', uid)]', '{''search_default_is_open'': 1, ''default_user_id'': uid}', NULL, 'current', 80, '<p>Nothing is assigned to you.</p>', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(43, 'All Tickets', 'ir.actions.act_window', 'helpdesk.ticket', 'list,kanban,calendar,graph,pivot,activity,form', NULL, 73, NULL, '{''search_default_is_open'': 1}', NULL, 'current', 80, '<p>No tickets yet.</p>', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(44, 'Tickets', 'ir.actions.act_window', 'helpdesk.ticket', 'list,kanban,graph,pivot,form', NULL, 73, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(45, 'Ticket Analysis', 'ir.actions.act_window', 'helpdesk.ticket', 'graph,pivot,list', NULL, 73, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(46, 'Time Promises', 'ir.actions.act_window', 'helpdesk.sla.status', 'graph,pivot,list', NULL, 81, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(47, 'Customer Ratings', 'ir.actions.act_window', 'helpdesk.ticket', 'list,graph,pivot,kanban,form', NULL, 73, '[(''rating'', ''!='', False)]', '{''search_default_rating'': 1}', NULL, 'current', 80, '<p>No ratings yet. Customers are asked when their ticket is solved.</p>', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(48, 'Helpdesk Overview', 'ir.actions.act_window', 'helpdesk.team', 'kanban,form', NULL, 92, NULL, '{}', NULL, 'current', 80, '<p>No teams yet.</p>', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(49, 'Helpdesk Teams', 'ir.actions.act_window', 'helpdesk.team', 'list,kanban,form', NULL, 92, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(50, 'Stages', 'ir.actions.act_window', 'helpdesk.stage', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(51, 'Time Promises', 'ir.actions.act_window', 'helpdesk.sla', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, '<p>No promises yet. Say within how many working hours a ticket reaches a stage.</p>', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(52, 'Tags', 'ir.actions.act_window', 'helpdesk.tag', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(53, 'Orders', 'ir.actions.act_window', 'sale.order', 'list,graph,pivot,activity,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, '<p>No orders yet. Create one and add its lines.</p>', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(54, 'Loyalty Cards', 'ir.actions.act_window', 'loyalty.card', 'list,form', NULL, NULL, NULL, '{}', NULL, 'current', 80, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO ir_config_parameter VALUES
	(1, 'database.uuid', '70b77dec-ede7-ab6b-796f-7b4d14c4438e', '2026-12-24 01:41:59.497088', '2026-12-24 01:41:59.497088', 1, 1),
	(2, 'database.files_place', 'yes', '2026-12-24 01:41:59.505084', '2026-12-24 01:41:59.505084', 1, 1);
INSERT INTO ir_cron VALUES
	(1, 'Clear away files nobody saved', 'ir.attachment', '_cron_clear', 1, 'hours', '2026-12-24 01:41:52.751618', NULL, true, 5, false, 0, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(2, 'Clear away old background jobs', 'ir.job', '_cron_clear', 1, 'days', '2026-12-24 01:41:52.833754', NULL, true, 5, false, 0, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(3, 'Send emails', 'mail.mail', '_cron_send', 1, 'hours', '2026-12-24 01:41:58.451703', NULL, true, 5, false, 0, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(4, 'Fetch emails', 'fetchmail.server', '_cron_fetch', 1, 'minutes', '2026-12-24 01:41:58.454242', NULL, true, 5, true, 0, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(5, 'Helpdesk: check time promises', 'helpdesk.sla.status', '_cron_check_promises', 5, 'minutes', '2026-12-24 01:41:59.132151', NULL, true, 5, false, 0, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(6, 'Helpdesk: close silent tickets', 'helpdesk.ticket', '_cron_close_silent', 1, 'days', '2026-12-24 01:41:59.13341', NULL, true, 5, false, 0, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO ir_filters VALUES
	(1, 'Mine', 2, '[[''state'',''='',''draft'']]', '{}', '[]', 'sale.order', false, true, NULL, '2026-12-24 01:42:51.267023', '2026-12-24 01:42:51.267023', 2, 2);
INSERT INTO ir_model VALUES
	(1, 'base', 'base', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(2, 'Currency', 'res.currency', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(3, 'Currency Rate', 'res.currency.rate', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(4, 'Country', 'res.country', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(5, 'Country state', 'res.country.state', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(9, 'Privileges', 'res.groups.privilege', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(10, 'Access Groups', 'res.groups', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(11, 'Role in Some Companies', 'res.groups.limit', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(12, 'Model Access', 'ir.model.access', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(13, 'Record Rule', 'ir.rule', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(14, 'Users API Keys', 'res.users.apikeys', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(15, 'User Session', 'res.users.session', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(16, 'Two-Factor Login', 'res.users.twofactor', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(17, 'Passkey', 'res.users.passkey', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(18, 'Passkey Question Answered', 'res.users.passkey.answered', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(19, 'Home Screen Picture', 'res.company.background', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(20, 'Password Link', 'res.users.password_link', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(21, 'AI Agent', 'res.users.agent', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(22, 'What an AI Agent May Touch', 'res.users.agent.app', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(23, 'What an AI Agent Did', 'res.users.agent.deed', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(24, 'User Login History', 'res.users.history', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(25, 'Models', 'ir.model', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(26, 'Model Data', 'ir.model.data', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(27, 'Module', 'ir.module.module', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(28, 'Sequence', 'ir.sequence', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(29, 'System Parameter', 'ir.config_parameter', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(30, 'Setting', 'ir.setting', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(33, 'Scheduled Actions', 'ir.cron', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(34, 'Triggered Actions', 'ir.cron.trigger', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(36, 'Deletion in Steps', 'ir.deletion', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(37, 'Record on its Way Out', 'ir.deletion.record', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(38, 'Filters', 'ir.filters', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(39, 'Attachment', 'ir.attachment', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(40, 'Deleted files still in the store', 'ir.attachment.going', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(41, 'Sealed Secrets', 'ir.secret', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(42, 'Certificate', 'ir.certificate', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(43, 'Certificate Authority Account', 'ir.acme.account', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(44, 'Certificate Authority Challenge', 'ir.acme.challenge', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(45, 'Values in words', 'ir.wording', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(46, 'Page opened from an email', 'ir.open.page', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(47, 'Link to a Page without a Login', 'ir.open.link', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(48, 'View', 'ir.ui.view', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(49, 'Action Window', 'ir.actions.act_window', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(50, 'Server Actions', 'ir.actions.server', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(51, 'Action URL', 'ir.actions.act_url', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(52, 'Client Action', 'ir.actions.client', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(53, 'Printer', 'ir.printer', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(54, 'Document sent to a printer', 'ir.printer.job', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(56, 'Menu', 'ir.ui.menu', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(8, 'User', 'res.users', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:58.187263', NULL, 1),
	(32, 'User Settings', 'res.users.settings', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:58.187263', NULL, 1),
	(35, 'Background Job', 'ir.job', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:58.187263', NULL, 1),
	(55, 'Notice to the operator', 'ir.notice', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:58.187263', NULL, 1),
	(57, 'Message', 'mail.message', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(58, 'Activity Type', 'mail.activity.type', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(59, 'Activity', 'mail.activity', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(60, 'Chatter', 'mail.thread', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(61, 'Activities', 'mail.activity.mixin', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(62, 'Notification', 'mail.notification', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(63, 'Mail Provider', 'mail.provider', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(64, 'Permission for a Mailbox', 'mail.permission', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(65, 'Outgoing Mail Server', 'ir.mail_server', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(66, 'Own Mailbox', 'mail.mailbox', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(67, 'Outgoing Email', 'mail.mail', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(68, 'Email Text', 'mail.template', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(69, 'Email Text in another Language', 'mail.template.other', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(70, 'Incoming Mail Server', 'fetchmail.server', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(71, 'Made from emails', 'mail.alias.mixin', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(72, 'Email Address', 'mail.alias', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(73, 'Received Email', 'mail.received', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(74, 'Activity', 'ir.job.activity', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(75, 'Message', 'ir.notice.message', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(76, 'Contact tag', 'res.partner.tag', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(77, 'Message', 'res.partner.message', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(78, 'Activity', 'res.partner.activity', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(79, 'Project Tags', 'project.tags', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(80, 'Task Stage', 'project.task.type', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(81, 'Project', 'project.project', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(82, 'Task', 'project.task', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(83, 'Message', 'project.project.message', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(84, 'Activity', 'project.project.activity', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(85, 'Message', 'project.task.message', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(86, 'Activity', 'project.task.activity', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(7, 'Companies', 'res.company', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:58.187263', NULL, 1),
	(87, 'Working Hours', 'resource.calendar', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(88, 'Work Detail', 'resource.calendar.attendance', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(89, 'Closed Days', 'resource.calendar.leaves', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(90, 'Ticket Tags', 'helpdesk.tag', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(91, 'Ticket Stage', 'helpdesk.stage', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(92, 'Who takes a Tag', 'helpdesk.tag.assignment', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(93, 'Helpdesk Team', 'helpdesk.team', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(94, 'Time Promise', 'helpdesk.sla', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(95, 'Ticket and Promise', 'helpdesk.sla.status', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(96, 'Helpdesk Ticket', 'helpdesk.ticket', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(97, 'Message', 'helpdesk.team.message', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(98, 'Message', 'helpdesk.ticket.message', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(99, 'Activity', 'helpdesk.ticket.activity', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(31, 'Settings', 'res.config.settings', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:58.187263', NULL, 1),
	(100, 'Sales order line', 'sale.order.line', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(101, 'Sales order', 'sale.order', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(102, 'Message', 'sale.order.message', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(103, 'Activity', 'sale.order.activity', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(6, 'Contact', 'res.partner', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:58.187263', NULL, 1),
	(104, 'Loyalty card', 'loyalty.card', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO ir_model_access VALUES
	(1, 'res_users group_user', true, 8, 1, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(2, 'res_users group_erp_manager', true, 8, 3, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(3, 'res_groups group_erp_manager', true, 10, 3, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(4, 'res_groups_limit group_erp_manager', true, 11, 3, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(5, 'ir_model_access group_erp_manager', true, 12, 3, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(6, 'ir_model_access group_system', true, 12, 7, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(7, 'ir_rule group_erp_manager', true, 13, 3, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(8, 'ir_rule group_system', true, 13, 7, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(9, 'ir_model group_erp_manager', true, 25, 3, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(10, 'ir_model group_system', true, 25, 7, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(11, 'res_partner group_user', true, 6, 1, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(12, 'res_partner group_partner_manager', true, 6, 2, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(13, 'res_company group_user', true, 7, 1, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(14, 'res_company group_erp_manager', true, 7, 3, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(15, 'res_country group_user', true, 4, 1, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(16, 'res_country group_system', true, 4, 7, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(17, 'res_country_state group_user', true, 5, 1, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(18, 'res_country_state group_system', true, 5, 7, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(19, 'res_currency group_user', true, 2, 1, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(20, 'res_currency group_system', true, 2, 7, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(21, 'res_currency_rate group_user', true, 3, 1, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(22, 'res_currency_rate group_system', true, 3, 7, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(23, 'res_groups_privilege group_erp_manager', true, 9, 3, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(24, 'res_groups_privilege group_system', true, 9, 7, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(25, 'ir_sequence group_user', true, 28, 1, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(26, 'ir_sequence group_system', true, 28, 7, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(27, 'ir_setting group_system', true, 30, 7, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(28, 'res_config_settings group_system', true, 31, 7, true, true, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(29, 'res_users_settings group_user', true, 32, 1, true, true, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(30, 'res_users_twofactor group_system', true, 16, 7, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(31, 'res_users_passkey group_system', true, 17, 7, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(32, 'res_users_passkey_answered group_system', true, 18, 7, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(33, 'res_users_agent group_system', true, 21, 7, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(34, 'res_users_agent_app group_system', true, 22, 7, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(35, 'res_users_agent_deed group_system', true, 23, 7, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(36, 'res_users_history group_system', true, 24, 7, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(37, 'ir_filters group_user', true, 38, 1, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(38, 'ir_job group_user', true, 35, 1, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(39, 'ir_ui_menu group_system', true, 56, 7, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(40, 'ir_actions_act_window group_system', true, 49, 7, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(41, 'ir_actions_server group_system', true, 50, 7, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(42, 'ir_actions_act_url group_system', true, 51, 7, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(43, 'ir_actions_client group_system', true, 52, 7, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(44, 'res_company_background group_user', true, 19, 1, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(45, 'res_company_background group_system', true, 19, 7, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(46, 'ir_certificate group_system', true, 42, 7, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(47, 'ir_printer group_user', true, 53, 1, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(48, 'ir_printer group_system', true, 53, 7, true, true, true, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(49, 'ir_printer_job group_user', true, 54, 1, true, false, false, false, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(50, 'ir_printer_job group_system', true, 54, 7, true, false, false, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(51, 'ir_notice group_system', true, 55, 7, true, true, false, true, 'allow', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(52, 'mail.activity.type user', true, 58, 1, true, false, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(53, 'mail.activity.type system', true, 58, 7, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(54, 'mail.notification user', true, 62, 1, true, false, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(55, 'ir.mail_server system', true, 65, 7, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(56, 'mail.mailbox user', true, 66, 1, true, false, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(57, 'mail.mail system', true, 67, 7, true, true, false, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(58, 'fetchmail.server system', true, 70, 7, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(59, 'mail.alias system', true, 72, 7, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(60, 'mail.received sorter', true, 73, 8, true, true, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(61, 'mail.received system', true, 73, 7, true, true, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(62, 'mail.provider system', true, 63, 7, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(63, 'mail.template system', true, 68, 7, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(64, 'mail.template.other system', true, 69, 7, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(65, 'res.partner.tag user', true, 76, 1, true, false, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(66, 'res.partner.tag contact manager', true, 76, 2, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(67, 'project.project user', true, 81, 9, true, false, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(68, 'project.project manager', true, 81, 10, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(69, 'project.task.type user', true, 80, 9, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(70, 'project.task user', true, 82, 9, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(71, 'project.tags user', true, 79, 9, true, false, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(72, 'project.tags manager', true, 79, 10, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(73, 'resource.calendar user', true, 87, 1, true, false, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(74, 'resource.calendar system', true, 87, 7, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(75, 'resource.calendar.attendance user', true, 88, 1, true, false, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(76, 'resource.calendar.attendance system', true, 88, 7, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(77, 'resource.calendar.leaves user', true, 89, 1, true, false, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(78, 'resource.calendar.leaves system', true, 89, 7, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(79, 'helpdesk.team user', true, 93, 11, true, false, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(80, 'helpdesk.team manager', true, 93, 12, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(81, 'helpdesk.stage user', true, 91, 11, true, false, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(82, 'helpdesk.stage manager', true, 91, 12, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(83, 'helpdesk.tag user', true, 90, 11, true, false, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(84, 'helpdesk.tag manager', true, 90, 12, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(85, 'helpdesk.tag.assignment user', true, 92, 11, true, false, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(86, 'helpdesk.tag.assignment manager', true, 92, 12, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(87, 'helpdesk.sla user', true, 94, 11, true, false, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(88, 'helpdesk.sla manager', true, 94, 12, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(89, 'helpdesk.sla.status user', true, 95, 11, true, false, false, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(90, 'helpdesk.ticket user', true, 96, 11, true, true, true, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(91, 'helpdesk.ticket manager', true, 96, 12, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(92, 'sale.order salesman', true, 101, 13, true, true, true, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(93, 'sale.order manager', true, 101, 15, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(94, 'sale.order.line salesman', true, 100, 13, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(95, 'res.partner salesman', true, 6, 13, true, true, true, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(96, 'loyalty.card user', true, 104, 16, true, true, true, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(97, 'loyalty.card manager', true, 104, 17, true, true, true, true, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(98, 'res.partner loyalty user', true, 6, 16, true, true, true, false, 'allow', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO ir_model_data VALUES
	(1, 'model_base', 'base', 'ir.model', 1, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(2, 'model_res_currency', 'base', 'ir.model', 2, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(3, 'model_res_currency_rate', 'base', 'ir.model', 3, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(4, 'model_res_country', 'base', 'ir.model', 4, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(5, 'model_res_country_state', 'base', 'ir.model', 5, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(6, 'model_res_partner', 'base', 'ir.model', 6, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(7, 'model_res_company', 'base', 'ir.model', 7, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(8, 'model_res_users', 'base', 'ir.model', 8, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(9, 'model_res_groups_privilege', 'base', 'ir.model', 9, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(10, 'model_res_groups', 'base', 'ir.model', 10, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(11, 'model_res_groups_limit', 'base', 'ir.model', 11, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(12, 'model_ir_model_access', 'base', 'ir.model', 12, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(13, 'model_ir_rule', 'base', 'ir.model', 13, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(14, 'model_res_users_apikeys', 'base', 'ir.model', 14, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(15, 'model_res_users_session', 'base', 'ir.model', 15, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(16, 'model_res_users_twofactor', 'base', 'ir.model', 16, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(17, 'model_res_users_passkey', 'base', 'ir.model', 17, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(18, 'model_res_users_passkey_answered', 'base', 'ir.model', 18, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(19, 'model_res_company_background', 'base', 'ir.model', 19, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(20, 'model_res_users_password_link', 'base', 'ir.model', 20, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(21, 'model_res_users_agent', 'base', 'ir.model', 21, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(22, 'model_res_users_agent_app', 'base', 'ir.model', 22, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(23, 'model_res_users_agent_deed', 'base', 'ir.model', 23, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(24, 'model_res_users_history', 'base', 'ir.model', 24, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(25, 'model_ir_model', 'base', 'ir.model', 25, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(26, 'model_ir_model_data', 'base', 'ir.model', 26, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(27, 'model_ir_module_module', 'base', 'ir.model', 27, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(28, 'model_ir_sequence', 'base', 'ir.model', 28, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(29, 'model_ir_config_parameter', 'base', 'ir.model', 29, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(30, 'model_ir_setting', 'base', 'ir.model', 30, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(31, 'model_res_config_settings', 'base', 'ir.model', 31, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(32, 'model_res_users_settings', 'base', 'ir.model', 32, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(33, 'model_ir_cron', 'base', 'ir.model', 33, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(34, 'model_ir_cron_trigger', 'base', 'ir.model', 34, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(35, 'model_ir_job', 'base', 'ir.model', 35, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(36, 'model_ir_deletion', 'base', 'ir.model', 36, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(37, 'model_ir_deletion_record', 'base', 'ir.model', 37, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(38, 'model_ir_filters', 'base', 'ir.model', 38, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(39, 'model_ir_attachment', 'base', 'ir.model', 39, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(40, 'model_ir_attachment_going', 'base', 'ir.model', 40, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(41, 'model_ir_secret', 'base', 'ir.model', 41, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(42, 'model_ir_certificate', 'base', 'ir.model', 42, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(43, 'model_ir_acme_account', 'base', 'ir.model', 43, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(44, 'model_ir_acme_challenge', 'base', 'ir.model', 44, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(45, 'model_ir_wording', 'base', 'ir.model', 45, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(46, 'model_ir_open_page', 'base', 'ir.model', 46, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(47, 'model_ir_open_link', 'base', 'ir.model', 47, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(48, 'model_ir_ui_view', 'base', 'ir.model', 48, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(49, 'model_ir_actions_act_window', 'base', 'ir.model', 49, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(50, 'model_ir_actions_server', 'base', 'ir.model', 50, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(51, 'model_ir_actions_act_url', 'base', 'ir.model', 51, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(52, 'model_ir_actions_client', 'base', 'ir.model', 52, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(53, 'model_ir_printer', 'base', 'ir.model', 53, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(54, 'model_ir_printer_job', 'base', 'ir.model', 54, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(55, 'model_ir_notice', 'base', 'ir.model', 55, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(56, 'model_ir_ui_menu', 'base', 'ir.model', 56, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(57, 'USD', 'base', 'res.currency', 1, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(58, 'EUR', 'base', 'res.currency', 2, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(59, 'GBP', 'base', 'res.currency', 3, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(60, 'JPY', 'base', 'res.currency', 4, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(61, 'CHF', 'base', 'res.currency', 5, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(62, 'CAD', 'base', 'res.currency', 6, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(63, 'AUD', 'base', 'res.currency', 7, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(64, 'NZD', 'base', 'res.currency', 8, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(65, 'CNY', 'base', 'res.currency', 9, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(66, 'HKD', 'base', 'res.currency', 10, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(67, 'SGD', 'base', 'res.currency', 11, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(68, 'INR', 'base', 'res.currency', 12, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(69, 'MXN', 'base', 'res.currency', 13, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(70, 'BRL', 'base', 'res.currency', 14, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(71, 'ZAR', 'base', 'res.currency', 15, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(72, 'SEK', 'base', 'res.currency', 16, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(73, 'NOK', 'base', 'res.currency', 17, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(74, 'DKK', 'base', 'res.currency', 18, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(75, 'PLN', 'base', 'res.currency', 19, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(76, 'AED', 'base', 'res.currency', 20, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(77, 'res_groups_privilege_administration', 'base', 'res.groups.privilege', 1, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(78, 'group_user', 'base', 'res.groups', 1, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(79, 'group_partner_manager', 'base', 'res.groups', 2, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(80, 'group_erp_manager', 'base', 'res.groups', 3, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(81, 'res_groups_privilege_export', 'base', 'res.groups.privilege', 2, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(82, 'group_allow_export', 'base', 'res.groups', 4, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(83, 'res_groups_privilege_import', 'base', 'res.groups.privilege', 3, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(84, 'group_allow_import', 'base', 'res.groups', 5, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(85, 'group_public', 'base', 'res.groups', 6, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(86, 'group_system', 'base', 'res.groups', 7, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(87, 'access_res_users_group_user', 'base', 'ir.model.access', 1, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(88, 'access_res_users_group_erp_manager', 'base', 'ir.model.access', 2, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(89, 'access_res_groups_group_erp_manager', 'base', 'ir.model.access', 3, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(90, 'access_res_groups_limit_group_erp_manager', 'base', 'ir.model.access', 4, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(91, 'access_ir_model_access_group_erp_manager', 'base', 'ir.model.access', 5, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(92, 'access_ir_model_access_group_system', 'base', 'ir.model.access', 6, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(93, 'access_ir_rule_group_erp_manager', 'base', 'ir.model.access', 7, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(94, 'access_ir_rule_group_system', 'base', 'ir.model.access', 8, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(95, 'access_ir_model_group_erp_manager', 'base', 'ir.model.access', 9, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(96, 'access_ir_model_group_system', 'base', 'ir.model.access', 10, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(97, 'access_res_partner_group_user', 'base', 'ir.model.access', 11, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(98, 'access_res_partner_group_partner_manager', 'base', 'ir.model.access', 12, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(99, 'access_res_company_group_user', 'base', 'ir.model.access', 13, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(100, 'access_res_company_group_erp_manager', 'base', 'ir.model.access', 14, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(101, 'access_res_country_group_user', 'base', 'ir.model.access', 15, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(102, 'access_res_country_group_system', 'base', 'ir.model.access', 16, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(103, 'access_res_country_state_group_user', 'base', 'ir.model.access', 17, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(104, 'access_res_country_state_group_system', 'base', 'ir.model.access', 18, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(105, 'access_res_currency_group_user', 'base', 'ir.model.access', 19, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(106, 'access_res_currency_group_system', 'base', 'ir.model.access', 20, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(107, 'access_res_currency_rate_group_user', 'base', 'ir.model.access', 21, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(108, 'access_res_currency_rate_group_system', 'base', 'ir.model.access', 22, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(109, 'access_res_groups_privilege_group_erp_manager', 'base', 'ir.model.access', 23, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(110, 'access_res_groups_privilege_group_system', 'base', 'ir.model.access', 24, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(111, 'access_ir_sequence_group_user', 'base', 'ir.model.access', 25, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(112, 'access_ir_sequence_group_system', 'base', 'ir.model.access', 26, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(113, 'access_ir_setting_group_system', 'base', 'ir.model.access', 27, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(114, 'access_res_config_settings_group_system', 'base', 'ir.model.access', 28, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(115, 'access_res_users_settings_group_user', 'base', 'ir.model.access', 29, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(116, 'access_res_users_twofactor_group_system', 'base', 'ir.model.access', 30, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(117, 'access_res_users_passkey_group_system', 'base', 'ir.model.access', 31, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(118, 'access_res_users_passkey_answered_group_system', 'base', 'ir.model.access', 32, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(119, 'access_res_users_agent_group_system', 'base', 'ir.model.access', 33, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(120, 'access_res_users_agent_app_group_system', 'base', 'ir.model.access', 34, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(121, 'access_res_users_agent_deed_group_system', 'base', 'ir.model.access', 35, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(122, 'access_res_users_history_group_system', 'base', 'ir.model.access', 36, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(123, 'access_ir_filters_group_user', 'base', 'ir.model.access', 37, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(124, 'access_ir_job_group_user', 'base', 'ir.model.access', 38, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(125, 'access_ir_ui_menu_group_system', 'base', 'ir.model.access', 39, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(126, 'access_ir_actions_act_window_group_system', 'base', 'ir.model.access', 40, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(127, 'access_ir_actions_server_group_system', 'base', 'ir.model.access', 41, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(128, 'access_ir_actions_act_url_group_system', 'base', 'ir.model.access', 42, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(129, 'access_ir_actions_client_group_system', 'base', 'ir.model.access', 43, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(130, 'access_res_company_background_group_user', 'base', 'ir.model.access', 44, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(131, 'access_res_company_background_group_system', 'base', 'ir.model.access', 45, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(132, 'access_ir_certificate_group_system', 'base', 'ir.model.access', 46, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(133, 'access_ir_printer_group_user', 'base', 'ir.model.access', 47, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(134, 'access_ir_printer_group_system', 'base', 'ir.model.access', 48, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(204, 'ad', 'base', 'res.country', 1, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(135, 'access_ir_printer_job_group_user', 'base', 'ir.model.access', 49, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(136, 'access_ir_printer_job_group_system', 'base', 'ir.model.access', 50, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(137, 'access_ir_notice_group_system', 'base', 'ir.model.access', 51, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(138, 'cron_clear_files', 'base', 'ir.cron', 1, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(139, 'view_users_form', 'base', 'ir.ui.view', 1, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(140, 'view_users_list', 'base', 'ir.ui.view', 2, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(141, 'view_users_search', 'base', 'ir.ui.view', 3, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(142, 'view_groups_form', 'base', 'ir.ui.view', 4, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(143, 'view_groups_list', 'base', 'ir.ui.view', 5, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(144, 'view_groups_search', 'base', 'ir.ui.view', 6, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(145, 'view_company_form', 'base', 'ir.ui.view', 7, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(146, 'view_company_list', 'base', 'ir.ui.view', 8, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(147, 'view_company_search', 'base', 'ir.ui.view', 9, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(148, 'res_config_settings_view_form', 'base', 'ir.ui.view', 10, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(149, 'res_users_settings_view_form', 'base', 'ir.ui.view', 11, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(150, 'action_general_configuration', 'base', 'ir.actions.act_window', 1, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(151, 'action_res_users', 'base', 'ir.actions.act_window', 2, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(152, 'action_res_groups', 'base', 'ir.actions.act_window', 3, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(153, 'action_res_company', 'base', 'ir.actions.act_window', 4, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(154, 'cron_clear_jobs', 'base', 'ir.cron', 2, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(155, 'view_job_form', 'base', 'ir.ui.view', 12, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(156, 'view_job_list', 'base', 'ir.ui.view', 13, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(157, 'view_job_search', 'base', 'ir.ui.view', 14, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(158, 'action_jobs', 'base', 'ir.actions.act_window', 5, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(159, 'view_country_form', 'base', 'ir.ui.view', 15, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(160, 'view_country_list', 'base', 'ir.ui.view', 16, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(161, 'view_res_company_background_list', 'base', 'ir.ui.view', 17, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(162, 'view_res_company_background_form', 'base', 'ir.ui.view', 18, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(163, 'action_res_company_background', 'base', 'ir.actions.act_window', 6, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(164, 'view_ir_printer_list', 'base', 'ir.ui.view', 19, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(165, 'view_ir_printer_form', 'base', 'ir.ui.view', 20, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(166, 'action_ir_printer', 'base', 'ir.actions.act_window', 7, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(167, 'view_ir_printer_job_list', 'base', 'ir.ui.view', 21, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(168, 'action_ir_printer_job', 'base', 'ir.actions.act_window', 8, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(169, 'view_ir_notice_list', 'base', 'ir.ui.view', 22, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(170, 'view_ir_notice_form', 'base', 'ir.ui.view', 23, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(171, 'view_ir_notice_search', 'base', 'ir.ui.view', 24, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(172, 'action_ir_notice', 'base', 'ir.actions.act_window', 9, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(173, 'action_country', 'base', 'ir.actions.act_window', 10, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(174, 'menu_administration', 'base', 'ir.ui.menu', 1, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(175, 'menu_config', 'base', 'ir.ui.menu', 2, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(176, 'menu_action_res_users', 'base', 'ir.ui.menu', 3, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(177, 'menu_action_res_groups', 'base', 'ir.ui.menu', 4, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(178, 'menu_action_res_company', 'base', 'ir.ui.menu', 5, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(179, 'menu_action_country', 'base', 'ir.ui.menu', 6, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(180, 'menu_action_res_company_background', 'base', 'ir.ui.menu', 7, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(181, 'menu_action_printers', 'base', 'ir.ui.menu', 8, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(182, 'menu_action_printer_jobs', 'base', 'ir.ui.menu', 9, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(183, 'menu_action_notices', 'base', 'ir.ui.menu', 10, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(184, 'menu_action_jobs', 'base', 'ir.ui.menu', 11, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(185, 'res_currency_rate_rule', 'base', 'ir.rule', 1, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(186, 'res_partner_rule', 'base', 'ir.rule', 2, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(187, 'res_company_rule_employee', 'base', 'ir.rule', 3, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(188, 'res_company_rule_erp_manager', 'base', 'ir.rule', 4, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(189, 'res_users_rule_employee', 'base', 'ir.rule', 5, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(190, 'res_users_rule_erp_manager', 'base', 'ir.rule', 6, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(191, 'res_company_background_rule', 'base', 'ir.rule', 7, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(192, 'ir_sequence_rule_company', 'base', 'ir.rule', 8, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(193, 'ir_sequence_rule_system', 'base', 'ir.rule', 9, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(194, 'ir_setting_company_rule', 'base', 'ir.rule', 10, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(195, 'ir_job_own_rule', 'base', 'ir.rule', 11, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(196, 'ir_job_see_all', 'base', 'ir.rule', 12, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(197, 'ir_filters_own_rule', 'base', 'ir.rule', 13, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(198, 'ir_filters_all_rule', 'base', 'ir.rule', 14, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(199, 'ir_printer_company_rule', 'base', 'ir.rule', 15, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(200, 'ir_printer_used_rule', 'base', 'ir.rule', 16, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(201, 'ir_printer_all_rule', 'base', 'ir.rule', 17, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(202, 'ir_printer_job_own_rule', 'base', 'ir.rule', 18, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(203, 'ir_printer_job_all_rule', 'base', 'ir.rule', 19, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(205, 'ae', 'base', 'res.country', 2, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(206, 'af', 'base', 'res.country', 3, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(207, 'ag', 'base', 'res.country', 4, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(208, 'ai', 'base', 'res.country', 5, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(209, 'al', 'base', 'res.country', 6, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(210, 'am', 'base', 'res.country', 7, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(211, 'ao', 'base', 'res.country', 8, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(212, 'aq', 'base', 'res.country', 9, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(213, 'ar', 'base', 'res.country', 10, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(214, 'as', 'base', 'res.country', 11, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(215, 'at', 'base', 'res.country', 12, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(216, 'au', 'base', 'res.country', 13, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(217, 'aw', 'base', 'res.country', 14, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(218, 'ax', 'base', 'res.country', 15, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(219, 'az', 'base', 'res.country', 16, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(220, 'ba', 'base', 'res.country', 17, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(221, 'bb', 'base', 'res.country', 18, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(222, 'bd', 'base', 'res.country', 19, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(223, 'be', 'base', 'res.country', 20, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(224, 'bf', 'base', 'res.country', 21, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(225, 'bg', 'base', 'res.country', 22, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(226, 'bh', 'base', 'res.country', 23, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(227, 'bi', 'base', 'res.country', 24, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(228, 'bj', 'base', 'res.country', 25, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(229, 'bl', 'base', 'res.country', 26, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(230, 'bm', 'base', 'res.country', 27, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(231, 'bn', 'base', 'res.country', 28, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(232, 'bo', 'base', 'res.country', 29, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(233, 'bq', 'base', 'res.country', 30, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(234, 'br', 'base', 'res.country', 31, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(235, 'bs', 'base', 'res.country', 32, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(236, 'bt', 'base', 'res.country', 33, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(237, 'bv', 'base', 'res.country', 34, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(238, 'bw', 'base', 'res.country', 35, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(239, 'by', 'base', 'res.country', 36, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(240, 'bz', 'base', 'res.country', 37, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(241, 'ca', 'base', 'res.country', 38, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(242, 'cc', 'base', 'res.country', 39, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(243, 'cd', 'base', 'res.country', 40, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(244, 'cf', 'base', 'res.country', 41, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(245, 'cg', 'base', 'res.country', 42, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(246, 'ch', 'base', 'res.country', 43, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(247, 'ci', 'base', 'res.country', 44, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(248, 'ck', 'base', 'res.country', 45, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(249, 'cl', 'base', 'res.country', 46, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(250, 'cm', 'base', 'res.country', 47, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(251, 'cn', 'base', 'res.country', 48, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(252, 'co', 'base', 'res.country', 49, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(253, 'cr', 'base', 'res.country', 50, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(254, 'cu', 'base', 'res.country', 51, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(255, 'cv', 'base', 'res.country', 52, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(256, 'cw', 'base', 'res.country', 53, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(257, 'cx', 'base', 'res.country', 54, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(258, 'cy', 'base', 'res.country', 55, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(259, 'cz', 'base', 'res.country', 56, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(260, 'de', 'base', 'res.country', 57, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(261, 'dj', 'base', 'res.country', 58, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(262, 'dk', 'base', 'res.country', 59, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(263, 'dm', 'base', 'res.country', 60, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(264, 'do', 'base', 'res.country', 61, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(265, 'dz', 'base', 'res.country', 62, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(266, 'ec', 'base', 'res.country', 63, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(267, 'ee', 'base', 'res.country', 64, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(268, 'eg', 'base', 'res.country', 65, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(269, 'eh', 'base', 'res.country', 66, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(270, 'er', 'base', 'res.country', 67, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(271, 'es', 'base', 'res.country', 68, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(272, 'et', 'base', 'res.country', 69, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(273, 'fi', 'base', 'res.country', 70, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(274, 'fj', 'base', 'res.country', 71, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(275, 'fk', 'base', 'res.country', 72, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(276, 'fm', 'base', 'res.country', 73, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(277, 'fo', 'base', 'res.country', 74, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(278, 'fr', 'base', 'res.country', 75, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(279, 'ga', 'base', 'res.country', 76, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(280, 'gb', 'base', 'res.country', 77, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(281, 'gd', 'base', 'res.country', 78, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(282, 'ge', 'base', 'res.country', 79, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(283, 'gf', 'base', 'res.country', 80, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(284, 'gg', 'base', 'res.country', 81, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(285, 'gh', 'base', 'res.country', 82, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(286, 'gi', 'base', 'res.country', 83, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(287, 'gl', 'base', 'res.country', 84, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(288, 'gm', 'base', 'res.country', 85, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(289, 'gn', 'base', 'res.country', 86, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(290, 'gp', 'base', 'res.country', 87, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(291, 'gq', 'base', 'res.country', 88, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(292, 'gr', 'base', 'res.country', 89, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(293, 'gs', 'base', 'res.country', 90, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(294, 'gt', 'base', 'res.country', 91, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(295, 'gu', 'base', 'res.country', 92, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(296, 'gw', 'base', 'res.country', 93, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(297, 'gy', 'base', 'res.country', 94, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(298, 'hk', 'base', 'res.country', 95, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(299, 'hm', 'base', 'res.country', 96, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(300, 'hn', 'base', 'res.country', 97, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(301, 'hr', 'base', 'res.country', 98, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(302, 'ht', 'base', 'res.country', 99, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(303, 'hu', 'base', 'res.country', 100, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(304, 'id', 'base', 'res.country', 101, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(305, 'ie', 'base', 'res.country', 102, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(306, 'il', 'base', 'res.country', 103, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(307, 'im', 'base', 'res.country', 104, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(308, 'in', 'base', 'res.country', 105, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(309, 'io', 'base', 'res.country', 106, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(310, 'iq', 'base', 'res.country', 107, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(311, 'ir', 'base', 'res.country', 108, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(312, 'is', 'base', 'res.country', 109, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(313, 'it', 'base', 'res.country', 110, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(314, 'je', 'base', 'res.country', 111, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(315, 'jm', 'base', 'res.country', 112, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(316, 'jo', 'base', 'res.country', 113, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(317, 'jp', 'base', 'res.country', 114, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(318, 'ke', 'base', 'res.country', 115, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(319, 'kg', 'base', 'res.country', 116, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(320, 'kh', 'base', 'res.country', 117, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(321, 'ki', 'base', 'res.country', 118, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(322, 'km', 'base', 'res.country', 119, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(323, 'kn', 'base', 'res.country', 120, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(324, 'kp', 'base', 'res.country', 121, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(325, 'kr', 'base', 'res.country', 122, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(326, 'kw', 'base', 'res.country', 123, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(327, 'ky', 'base', 'res.country', 124, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(328, 'kz', 'base', 'res.country', 125, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(329, 'la', 'base', 'res.country', 126, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(330, 'lb', 'base', 'res.country', 127, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(331, 'lc', 'base', 'res.country', 128, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(332, 'li', 'base', 'res.country', 129, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(333, 'lk', 'base', 'res.country', 130, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(334, 'lr', 'base', 'res.country', 131, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(335, 'ls', 'base', 'res.country', 132, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(336, 'lt', 'base', 'res.country', 133, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(337, 'lu', 'base', 'res.country', 134, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(338, 'lv', 'base', 'res.country', 135, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(339, 'ly', 'base', 'res.country', 136, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(340, 'ma', 'base', 'res.country', 137, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(341, 'mc', 'base', 'res.country', 138, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(342, 'md', 'base', 'res.country', 139, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(343, 'me', 'base', 'res.country', 140, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(344, 'mf', 'base', 'res.country', 141, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(345, 'mg', 'base', 'res.country', 142, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(346, 'mh', 'base', 'res.country', 143, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(347, 'mk', 'base', 'res.country', 144, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(348, 'ml', 'base', 'res.country', 145, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(349, 'mm', 'base', 'res.country', 146, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(350, 'mn', 'base', 'res.country', 147, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(351, 'mo', 'base', 'res.country', 148, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(352, 'mp', 'base', 'res.country', 149, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(353, 'mq', 'base', 'res.country', 150, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(354, 'mr', 'base', 'res.country', 151, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(355, 'ms', 'base', 'res.country', 152, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(356, 'mt', 'base', 'res.country', 153, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(357, 'mu', 'base', 'res.country', 154, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(358, 'mv', 'base', 'res.country', 155, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(359, 'mw', 'base', 'res.country', 156, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(360, 'mx', 'base', 'res.country', 157, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(361, 'my', 'base', 'res.country', 158, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(362, 'mz', 'base', 'res.country', 159, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(363, 'na', 'base', 'res.country', 160, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(364, 'nc', 'base', 'res.country', 161, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(365, 'ne', 'base', 'res.country', 162, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(366, 'nf', 'base', 'res.country', 163, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(367, 'ng', 'base', 'res.country', 164, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(368, 'ni', 'base', 'res.country', 165, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(369, 'nl', 'base', 'res.country', 166, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(370, 'no', 'base', 'res.country', 167, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(371, 'np', 'base', 'res.country', 168, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(372, 'nr', 'base', 'res.country', 169, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(373, 'nu', 'base', 'res.country', 170, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(374, 'nz', 'base', 'res.country', 171, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(375, 'om', 'base', 'res.country', 172, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(376, 'pa', 'base', 'res.country', 173, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(377, 'pe', 'base', 'res.country', 174, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(378, 'pf', 'base', 'res.country', 175, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(379, 'pg', 'base', 'res.country', 176, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(380, 'ph', 'base', 'res.country', 177, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(381, 'pk', 'base', 'res.country', 178, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(382, 'pl', 'base', 'res.country', 179, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(383, 'pm', 'base', 'res.country', 180, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(384, 'pn', 'base', 'res.country', 181, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(385, 'pr', 'base', 'res.country', 182, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(386, 'ps', 'base', 'res.country', 183, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(387, 'pt', 'base', 'res.country', 184, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(388, 'pw', 'base', 'res.country', 185, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(389, 'py', 'base', 'res.country', 186, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(390, 'qa', 'base', 'res.country', 187, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(391, 're', 'base', 'res.country', 188, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(392, 'ro', 'base', 'res.country', 189, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(393, 'rs', 'base', 'res.country', 190, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(394, 'ru', 'base', 'res.country', 191, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(395, 'rw', 'base', 'res.country', 192, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(396, 'sa', 'base', 'res.country', 193, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(397, 'sb', 'base', 'res.country', 194, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(398, 'sc', 'base', 'res.country', 195, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(399, 'sd', 'base', 'res.country', 196, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(400, 'se', 'base', 'res.country', 197, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(401, 'sg', 'base', 'res.country', 198, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(402, 'sh', 'base', 'res.country', 199, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(403, 'si', 'base', 'res.country', 200, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(404, 'sj', 'base', 'res.country', 201, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(405, 'sk', 'base', 'res.country', 202, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(406, 'sl', 'base', 'res.country', 203, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(407, 'sm', 'base', 'res.country', 204, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(408, 'sn', 'base', 'res.country', 205, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(409, 'so', 'base', 'res.country', 206, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(410, 'sr', 'base', 'res.country', 207, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(411, 'ss', 'base', 'res.country', 208, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(412, 'st', 'base', 'res.country', 209, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(413, 'sv', 'base', 'res.country', 210, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(414, 'sx', 'base', 'res.country', 211, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(415, 'sy', 'base', 'res.country', 212, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(416, 'sz', 'base', 'res.country', 213, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(417, 'tc', 'base', 'res.country', 214, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(418, 'td', 'base', 'res.country', 215, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(419, 'tf', 'base', 'res.country', 216, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(420, 'tg', 'base', 'res.country', 217, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(421, 'th', 'base', 'res.country', 218, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(422, 'tj', 'base', 'res.country', 219, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(423, 'tk', 'base', 'res.country', 220, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(424, 'tl', 'base', 'res.country', 221, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(425, 'tm', 'base', 'res.country', 222, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(426, 'tn', 'base', 'res.country', 223, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(427, 'to', 'base', 'res.country', 224, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(428, 'tr', 'base', 'res.country', 225, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(429, 'tt', 'base', 'res.country', 226, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(430, 'tv', 'base', 'res.country', 227, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(431, 'tw', 'base', 'res.country', 228, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(432, 'tz', 'base', 'res.country', 229, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(433, 'ua', 'base', 'res.country', 230, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(434, 'ug', 'base', 'res.country', 231, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(435, 'um', 'base', 'res.country', 232, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(436, 'us', 'base', 'res.country', 233, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(437, 'uy', 'base', 'res.country', 234, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(438, 'uz', 'base', 'res.country', 235, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(439, 'va', 'base', 'res.country', 236, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(440, 'vc', 'base', 'res.country', 237, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(441, 've', 'base', 'res.country', 238, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(442, 'vg', 'base', 'res.country', 239, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(443, 'vi', 'base', 'res.country', 240, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(444, 'vn', 'base', 'res.country', 241, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(445, 'vu', 'base', 'res.country', 242, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(446, 'wf', 'base', 'res.country', 243, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(447, 'ws', 'base', 'res.country', 244, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(448, 'ye', 'base', 'res.country', 245, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(449, 'yt', 'base', 'res.country', 246, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(450, 'za', 'base', 'res.country', 247, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(451, 'zm', 'base', 'res.country', 248, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(452, 'zw', 'base', 'res.country', 249, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(453, 'state_us_al', 'base', 'res.country.state', 1, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(454, 'state_us_ak', 'base', 'res.country.state', 2, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(455, 'state_us_az', 'base', 'res.country.state', 3, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(456, 'state_us_ar', 'base', 'res.country.state', 4, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(457, 'state_us_ca', 'base', 'res.country.state', 5, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(458, 'state_us_co', 'base', 'res.country.state', 6, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(459, 'state_us_ct', 'base', 'res.country.state', 7, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(460, 'state_us_de', 'base', 'res.country.state', 8, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(461, 'state_us_dc', 'base', 'res.country.state', 9, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(462, 'state_us_fl', 'base', 'res.country.state', 10, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(463, 'state_us_ga', 'base', 'res.country.state', 11, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(464, 'state_us_hi', 'base', 'res.country.state', 12, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(465, 'state_us_id', 'base', 'res.country.state', 13, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(466, 'state_us_il', 'base', 'res.country.state', 14, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(467, 'state_us_in', 'base', 'res.country.state', 15, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(468, 'state_us_ia', 'base', 'res.country.state', 16, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(469, 'state_us_ks', 'base', 'res.country.state', 17, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(470, 'state_us_ky', 'base', 'res.country.state', 18, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(471, 'state_us_la', 'base', 'res.country.state', 19, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(472, 'state_us_me', 'base', 'res.country.state', 20, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(473, 'state_us_md', 'base', 'res.country.state', 21, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(474, 'state_us_ma', 'base', 'res.country.state', 22, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(475, 'state_us_mi', 'base', 'res.country.state', 23, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(476, 'state_us_mn', 'base', 'res.country.state', 24, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(477, 'state_us_ms', 'base', 'res.country.state', 25, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(478, 'state_us_mo', 'base', 'res.country.state', 26, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(479, 'state_us_mt', 'base', 'res.country.state', 27, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(480, 'state_us_ne', 'base', 'res.country.state', 28, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(481, 'state_us_nv', 'base', 'res.country.state', 29, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(482, 'state_us_nh', 'base', 'res.country.state', 30, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(483, 'state_us_nj', 'base', 'res.country.state', 31, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(484, 'state_us_nm', 'base', 'res.country.state', 32, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(485, 'state_us_ny', 'base', 'res.country.state', 33, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(486, 'state_us_nc', 'base', 'res.country.state', 34, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(487, 'state_us_nd', 'base', 'res.country.state', 35, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(488, 'state_us_oh', 'base', 'res.country.state', 36, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(489, 'state_us_ok', 'base', 'res.country.state', 37, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(490, 'state_us_or', 'base', 'res.country.state', 38, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(491, 'state_us_pa', 'base', 'res.country.state', 39, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(492, 'state_us_ri', 'base', 'res.country.state', 40, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(493, 'state_us_sc', 'base', 'res.country.state', 41, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(494, 'state_us_sd', 'base', 'res.country.state', 42, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(495, 'state_us_tn', 'base', 'res.country.state', 43, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(496, 'state_us_tx', 'base', 'res.country.state', 44, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(497, 'state_us_ut', 'base', 'res.country.state', 45, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(498, 'state_us_vt', 'base', 'res.country.state', 46, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(499, 'state_us_va', 'base', 'res.country.state', 47, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(500, 'state_us_wa', 'base', 'res.country.state', 48, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL);
INSERT INTO ir_model_data VALUES
	(501, 'state_us_wv', 'base', 'res.country.state', 49, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(502, 'state_us_wi', 'base', 'res.country.state', 50, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(503, 'state_us_wy', 'base', 'res.country.state', 51, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(504, 'state_ca_ab', 'base', 'res.country.state', 52, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(505, 'state_ca_bc', 'base', 'res.country.state', 53, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(506, 'state_ca_mb', 'base', 'res.country.state', 54, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(507, 'state_ca_nb', 'base', 'res.country.state', 55, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(508, 'state_ca_nl', 'base', 'res.country.state', 56, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(509, 'state_ca_ns', 'base', 'res.country.state', 57, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(510, 'state_ca_nt', 'base', 'res.country.state', 58, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(511, 'state_ca_nu', 'base', 'res.country.state', 59, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(512, 'state_ca_on', 'base', 'res.country.state', 60, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(513, 'state_ca_pe', 'base', 'res.country.state', 61, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(514, 'state_ca_qc', 'base', 'res.country.state', 62, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(515, 'state_ca_sk', 'base', 'res.country.state', 63, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(516, 'state_ca_yt', 'base', 'res.country.state', 64, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(517, 'main_partner', 'base', 'res.partner', 1, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(518, 'main_company', 'base', 'res.company', 1, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(519, 'partner_root', 'base', 'res.partner', 2, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(520, 'user_root', 'base', 'res.users', 1, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(521, 'partner_admin', 'base', 'res.partner', 3, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', 1, 1),
	(522, 'user_admin', 'base', 'res.users', 2, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', 1, 1),
	(523, 'partner_public', 'base', 'res.partner', 4, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', 1, 1),
	(524, 'user_public', 'base', 'res.users', 3, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', 1, 1),
	(708, 'model_res_users', 'mail', 'ir.model', 8, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(709, 'model_res_config_settings', 'mail', 'ir.model', 31, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(710, 'model_res_users_settings', 'mail', 'ir.model', 32, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(711, 'model_ir_job', 'mail', 'ir.model', 35, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(712, 'model_ir_notice', 'mail', 'ir.model', 55, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(713, 'model_mail_message', 'mail', 'ir.model', 57, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(714, 'model_mail_activity_type', 'mail', 'ir.model', 58, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(715, 'model_mail_activity', 'mail', 'ir.model', 59, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(716, 'model_mail_thread', 'mail', 'ir.model', 60, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(717, 'model_mail_activity_mixin', 'mail', 'ir.model', 61, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(718, 'model_mail_notification', 'mail', 'ir.model', 62, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(719, 'model_mail_provider', 'mail', 'ir.model', 63, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(720, 'model_mail_permission', 'mail', 'ir.model', 64, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(721, 'model_ir_mail_server', 'mail', 'ir.model', 65, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(722, 'model_mail_mailbox', 'mail', 'ir.model', 66, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(723, 'model_mail_mail', 'mail', 'ir.model', 67, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(724, 'model_mail_template', 'mail', 'ir.model', 68, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(725, 'model_mail_template_other', 'mail', 'ir.model', 69, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(726, 'model_fetchmail_server', 'mail', 'ir.model', 70, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(727, 'model_mail_alias_mixin', 'mail', 'ir.model', 71, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(728, 'model_mail_alias', 'mail', 'ir.model', 72, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(729, 'model_mail_received', 'mail', 'ir.model', 73, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(730, 'model_ir_job_activity', 'mail', 'ir.model', 74, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(731, 'model_ir_notice_message', 'mail', 'ir.model', 75, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(732, 'res_groups_privilege_mail', 'mail', 'res.groups.privilege', 9, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(733, 'group_mail_sorter', 'mail', 'res.groups', 8, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(734, 'access_mail_activity_type_user', 'mail', 'ir.model.access', 52, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(735, 'access_mail_activity_type_system', 'mail', 'ir.model.access', 53, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(736, 'access_mail_notification_user', 'mail', 'ir.model.access', 54, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(737, 'access_ir_mail_server_system', 'mail', 'ir.model.access', 55, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(738, 'access_mail_mailbox_user', 'mail', 'ir.model.access', 56, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(739, 'access_mail_mail_system', 'mail', 'ir.model.access', 57, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(740, 'access_fetchmail_server_system', 'mail', 'ir.model.access', 58, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(741, 'access_mail_alias_system', 'mail', 'ir.model.access', 59, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(742, 'access_mail_received_sorter', 'mail', 'ir.model.access', 60, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(743, 'access_mail_received_system', 'mail', 'ir.model.access', 61, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(744, 'access_mail_provider_system', 'mail', 'ir.model.access', 62, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(745, 'access_mail_template_system', 'mail', 'ir.model.access', 63, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(746, 'access_mail_template_other_system', 'mail', 'ir.model.access', 64, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(747, 'mail_activity_data_call', 'mail', 'mail.activity.type', 1, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(748, 'mail_activity_data_meeting', 'mail', 'mail.activity.type', 2, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(749, 'mail_activity_data_todo', 'mail', 'mail.activity.type', 3, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(750, 'ir_cron_mail_send', 'mail', 'ir.cron', 3, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(751, 'ir_cron_mail_fetch', 'mail', 'ir.cron', 4, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(752, 'provider_google', 'mail', 'mail.provider', 1, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(753, 'provider_microsoft', 'mail', 'mail.provider', 2, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(754, 'view_mail_server_form', 'mail', 'ir.ui.view', 25, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(755, 'view_mail_server_list', 'mail', 'ir.ui.view', 26, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(756, 'view_mail_mail_form', 'mail', 'ir.ui.view', 27, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(757, 'view_mail_mail_list', 'mail', 'ir.ui.view', 28, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(758, 'view_mail_mail_search', 'mail', 'ir.ui.view', 29, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(759, 'view_mail_provider_form', 'mail', 'ir.ui.view', 30, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(760, 'view_mail_provider_list', 'mail', 'ir.ui.view', 31, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(761, 'action_mail_provider', 'mail', 'ir.actions.act_window', 25, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(762, 'action_mail_server', 'mail', 'ir.actions.act_window', 26, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(763, 'action_mail_mail', 'mail', 'ir.actions.act_window', 27, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(764, 'res_users_settings_view_form', 'mail', 'ir.ui.view', 32, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(765, 'view_fetchmail_server_form', 'mail', 'ir.ui.view', 33, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(766, 'view_fetchmail_server_list', 'mail', 'ir.ui.view', 34, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(767, 'view_mail_alias_form', 'mail', 'ir.ui.view', 35, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(768, 'view_mail_alias_list', 'mail', 'ir.ui.view', 36, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(769, 'view_mail_received_form', 'mail', 'ir.ui.view', 37, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(770, 'view_mail_received_list', 'mail', 'ir.ui.view', 38, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(771, 'view_mail_received_search', 'mail', 'ir.ui.view', 39, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(772, 'action_fetchmail_server', 'mail', 'ir.actions.act_window', 28, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(773, 'action_mail_alias', 'mail', 'ir.actions.act_window', 29, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(774, 'action_mail_received', 'mail', 'ir.actions.act_window', 30, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(775, 'menu_mail_received_root', 'mail', 'ir.ui.menu', 25, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(776, 'view_mail_template_form', 'mail', 'ir.ui.view', 40, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(777, 'view_mail_template_list', 'mail', 'ir.ui.view', 41, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(778, 'view_mail_template_other_form', 'mail', 'ir.ui.view', 42, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(779, 'action_mail_template', 'mail', 'ir.actions.act_window', 31, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(780, 'res_config_settings_view_form', 'mail', 'ir.ui.view', 43, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(781, 'mail_notification_none_rule', 'mail', 'ir.rule', 25, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(782, 'mail_permission_none_rule', 'mail', 'ir.rule', 26, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(783, 'mail_mailbox_own_rule', 'mail', 'ir.rule', 27, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(784, 'mail_received_sort_rule', 'mail', 'ir.rule', 28, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(785, 'model_res_partner', 'contacts', 'ir.model', 6, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(786, 'model_res_partner_tag', 'contacts', 'ir.model', 76, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(787, 'model_res_partner_message', 'contacts', 'ir.model', 77, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(788, 'model_res_partner_activity', 'contacts', 'ir.model', 78, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(789, 'access_res_partner_tag_user', 'contacts', 'ir.model.access', 65, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(790, 'access_res_partner_tag_manager', 'contacts', 'ir.model.access', 66, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(791, 'tag_customer', 'contacts', 'res.partner.tag', 1, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(792, 'tag_supplier', 'contacts', 'res.partner.tag', 2, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(793, 'view_partner_form', 'contacts', 'ir.ui.view', 44, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(794, 'view_partner_kanban', 'contacts', 'ir.ui.view', 45, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(795, 'view_partner_list', 'contacts', 'ir.ui.view', 46, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(796, 'view_partner_search', 'contacts', 'ir.ui.view', 47, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(797, 'view_partner_tag_list', 'contacts', 'ir.ui.view', 48, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(798, 'action_partners', 'contacts', 'ir.actions.act_window', 32, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(799, 'action_partner_tags', 'contacts', 'ir.actions.act_window', 33, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(800, 'menu_contacts_root', 'contacts', 'ir.ui.menu', 26, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(801, 'menu_contacts', 'contacts', 'ir.ui.menu', 27, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(802, 'menu_contacts_config', 'contacts', 'ir.ui.menu', 28, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(803, 'menu_partner_tags', 'contacts', 'ir.ui.menu', 29, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(804, 'document_partner', 'contacts', 'ir.ui.view', 49, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(805, 'model_project_tags', 'project', 'ir.model', 79, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(806, 'model_project_task_type', 'project', 'ir.model', 80, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(807, 'model_project_project', 'project', 'ir.model', 81, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(808, 'model_project_task', 'project', 'ir.model', 82, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(809, 'model_project_project_message', 'project', 'ir.model', 83, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(810, 'model_project_project_activity', 'project', 'ir.model', 84, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(811, 'model_project_task_message', 'project', 'ir.model', 85, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(812, 'model_project_task_activity', 'project', 'ir.model', 86, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(813, 'res_groups_privilege_project', 'project', 'res.groups.privilege', 10, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(814, 'group_project_user', 'project', 'res.groups', 9, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(815, 'group_project_manager', 'project', 'res.groups', 10, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(816, 'access_project_project', 'project', 'ir.model.access', 67, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(817, 'access_project_project_manager', 'project', 'ir.model.access', 68, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(818, 'access_project_task_type_project_user', 'project', 'ir.model.access', 69, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(819, 'access_project_task', 'project', 'ir.model.access', 70, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(820, 'access_project_tags_all', 'project', 'ir.model.access', 71, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(821, 'access_project_tags_manager', 'project', 'ir.model.access', 72, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(822, 'task_type_edit', 'project', 'ir.ui.view', 50, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(823, 'task_type_tree', 'project', 'ir.ui.view', 51, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(824, 'project_tags_tree_view', 'project', 'ir.ui.view', 52, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(825, 'project_tags_form_view', 'project', 'ir.ui.view', 53, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(826, 'view_task_search_form', 'project', 'ir.ui.view', 54, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(827, 'view_task_kanban', 'project', 'ir.ui.view', 55, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(828, 'view_task_list', 'project', 'ir.ui.view', 56, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(829, 'view_task_form', 'project', 'ir.ui.view', 57, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(830, 'view_project_task_calendar', 'project', 'ir.ui.view', 58, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(831, 'view_project_task_gantt', 'project', 'ir.ui.view', 59, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(832, 'view_project_task_activity', 'project', 'ir.ui.view', 60, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(833, 'view_project_task_graph', 'project', 'ir.ui.view', 61, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(834, 'view_project_task_pivot', 'project', 'ir.ui.view', 62, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(835, 'act_project_project_2_project_task_all', 'project', 'ir.actions.act_window', 34, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(836, 'action_view_all_task', 'project', 'ir.actions.act_window', 35, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(837, 'action_view_my_task', 'project', 'ir.actions.act_window', 36, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(838, 'view_project_project_filter', 'project', 'ir.ui.view', 63, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(839, 'view_project_kanban', 'project', 'ir.ui.view', 64, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(840, 'view_project', 'project', 'ir.ui.view', 65, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(841, 'edit_project', 'project', 'ir.ui.view', 66, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(842, 'view_project_project_calendar', 'project', 'ir.ui.view', 67, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(843, 'view_project_project_gantt', 'project', 'ir.ui.view', 68, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(844, 'open_view_project_all', 'project', 'ir.actions.act_window', 37, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(845, 'open_task_type_form', 'project', 'ir.actions.act_window', 38, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(846, 'project_tags_action', 'project', 'ir.actions.act_window', 39, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(847, 'menu_main_pm', 'project', 'ir.ui.menu', 30, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(848, 'menu_projects', 'project', 'ir.ui.menu', 31, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(849, 'menu_project_management', 'project', 'ir.ui.menu', 32, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(850, 'menu_project_management_my_tasks', 'project', 'ir.ui.menu', 33, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(851, 'menu_project_management_all_tasks', 'project', 'ir.ui.menu', 34, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(852, 'menu_project_config', 'project', 'ir.ui.menu', 35, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(853, 'menu_project_config_project_stage', 'project', 'ir.ui.menu', 36, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(854, 'menu_project_tags_act', 'project', 'ir.ui.menu', 37, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(855, 'document_task', 'project', 'ir.ui.view', 69, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(856, 'project_comp_rule', 'project', 'ir.rule', 29, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(857, 'project_public_members_rule', 'project', 'ir.rule', 30, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(858, 'project_project_manager_rule', 'project', 'ir.rule', 31, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(859, 'task_comp_rule', 'project', 'ir.rule', 32, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(860, 'task_visibility_rule', 'project', 'ir.rule', 33, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(861, 'project_manager_all_project_tasks_rule', 'project', 'ir.rule', 34, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(862, 'model_res_company', 'resource', 'ir.model', 7, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(863, 'model_resource_calendar', 'resource', 'ir.model', 87, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(864, 'model_resource_calendar_attendance', 'resource', 'ir.model', 88, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(865, 'model_resource_calendar_leaves', 'resource', 'ir.model', 89, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(866, 'access_resource_calendar_user', 'resource', 'ir.model.access', 73, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(867, 'access_resource_calendar_system', 'resource', 'ir.model.access', 74, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(868, 'access_resource_calendar_attendance_user', 'resource', 'ir.model.access', 75, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(869, 'access_resource_calendar_attendance_system', 'resource', 'ir.model.access', 76, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(870, 'access_resource_calendar_leaves_user', 'resource', 'ir.model.access', 77, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(871, 'access_resource_calendar_leaves_system', 'resource', 'ir.model.access', 78, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(872, 'resource_calendar_std', 'resource', 'resource.calendar', 1, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(873, 'resource_calendar_form', 'resource', 'ir.ui.view', 70, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(874, 'resource_calendar_list', 'resource', 'ir.ui.view', 71, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(875, 'action_resource_calendar', 'resource', 'ir.actions.act_window', 40, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(876, 'menu_resource_calendar', 'resource', 'ir.ui.menu', 38, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(877, 'view_company_form', 'resource', 'ir.ui.view', 72, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(878, 'resource_calendar_comp_rule', 'resource', 'ir.rule', 35, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(879, 'resource_calendar_attendance_comp_rule', 'resource', 'ir.rule', 36, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(880, 'resource_calendar_leaves_comp_rule', 'resource', 'ir.rule', 37, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(881, 'model_helpdesk_tag', 'helpdesk', 'ir.model', 90, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(882, 'model_helpdesk_stage', 'helpdesk', 'ir.model', 91, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(883, 'model_helpdesk_tag_assignment', 'helpdesk', 'ir.model', 92, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(884, 'model_helpdesk_team', 'helpdesk', 'ir.model', 93, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(885, 'model_helpdesk_sla', 'helpdesk', 'ir.model', 94, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(886, 'model_helpdesk_sla_status', 'helpdesk', 'ir.model', 95, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(887, 'model_helpdesk_ticket', 'helpdesk', 'ir.model', 96, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(888, 'model_helpdesk_team_message', 'helpdesk', 'ir.model', 97, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(889, 'model_helpdesk_ticket_message', 'helpdesk', 'ir.model', 98, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(890, 'model_helpdesk_ticket_activity', 'helpdesk', 'ir.model', 99, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(891, 'res_groups_privilege_helpdesk', 'helpdesk', 'res.groups.privilege', 11, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(892, 'group_helpdesk_user', 'helpdesk', 'res.groups', 11, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(893, 'group_helpdesk_manager', 'helpdesk', 'res.groups', 12, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(894, 'access_helpdesk_team_user', 'helpdesk', 'ir.model.access', 79, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(895, 'access_helpdesk_team_manager', 'helpdesk', 'ir.model.access', 80, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(896, 'access_helpdesk_stage_user', 'helpdesk', 'ir.model.access', 81, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(897, 'access_helpdesk_stage_manager', 'helpdesk', 'ir.model.access', 82, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(898, 'access_helpdesk_tag_user', 'helpdesk', 'ir.model.access', 83, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(899, 'access_helpdesk_tag_manager', 'helpdesk', 'ir.model.access', 84, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(900, 'access_helpdesk_tag_assignment_user', 'helpdesk', 'ir.model.access', 85, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(901, 'access_helpdesk_tag_assignment_manager', 'helpdesk', 'ir.model.access', 86, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(902, 'access_helpdesk_sla_user', 'helpdesk', 'ir.model.access', 87, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(903, 'access_helpdesk_sla_manager', 'helpdesk', 'ir.model.access', 88, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(904, 'access_helpdesk_sla_status_user', 'helpdesk', 'ir.model.access', 89, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(905, 'access_helpdesk_ticket_user', 'helpdesk', 'ir.model.access', 90, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(906, 'access_helpdesk_ticket_manager', 'helpdesk', 'ir.model.access', 91, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(907, 'seq_helpdesk_ticket', 'helpdesk', 'ir.sequence', 1, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(908, 'new_ticket_request_email_template', 'helpdesk', 'mail.template', 1, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(909, 'solved_ticket_request_email_template', 'helpdesk', 'mail.template', 2, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(910, 'stage_new', 'helpdesk', 'helpdesk.stage', 1, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(911, 'stage_in_progress', 'helpdesk', 'helpdesk.stage', 2, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(912, 'stage_on_hold', 'helpdesk', 'helpdesk.stage', 3, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(913, 'stage_solved', 'helpdesk', 'helpdesk.stage', 4, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(914, 'stage_cancelled', 'helpdesk', 'helpdesk.stage', 5, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(915, 'helpdesk_team1', 'helpdesk', 'helpdesk.team', 1, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(916, 'ir_cron_check_promises', 'helpdesk', 'ir.cron', 5, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(917, 'ir_cron_auto_close_ticket', 'helpdesk', 'ir.cron', 6, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(918, 'helpdesk_tickets_view_search', 'helpdesk', 'ir.ui.view', 73, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(919, 'helpdesk_ticket_view_kanban', 'helpdesk', 'ir.ui.view', 74, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(920, 'helpdesk_tickets_view_tree', 'helpdesk', 'ir.ui.view', 75, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(921, 'helpdesk_ticket_view_form', 'helpdesk', 'ir.ui.view', 76, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(922, 'helpdesk_ticket_view_calendar', 'helpdesk', 'ir.ui.view', 77, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(923, 'helpdesk_ticket_view_activity', 'helpdesk', 'ir.ui.view', 78, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(924, 'helpdesk_ticket_view_graph', 'helpdesk', 'ir.ui.view', 79, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(925, 'helpdesk_ticket_view_pivot', 'helpdesk', 'ir.ui.view', 80, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(926, 'helpdesk_sla_status_view_search', 'helpdesk', 'ir.ui.view', 81, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(927, 'helpdesk_sla_status_view_list', 'helpdesk', 'ir.ui.view', 82, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(928, 'helpdesk_sla_status_view_graph', 'helpdesk', 'ir.ui.view', 83, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(929, 'helpdesk_sla_status_view_pivot', 'helpdesk', 'ir.ui.view', 84, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(930, 'helpdesk_ticket_action_team', 'helpdesk', 'ir.actions.act_window', 41, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(931, 'helpdesk_ticket_action_main_my', 'helpdesk', 'ir.actions.act_window', 42, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(932, 'helpdesk_ticket_action_main_tree', 'helpdesk', 'ir.actions.act_window', 43, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(933, 'helpdesk_ticket_action_tiles', 'helpdesk', 'ir.actions.act_window', 44, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(934, 'helpdesk_ticket_analysis_action', 'helpdesk', 'ir.actions.act_window', 45, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(935, 'helpdesk_sla_report_analysis_action', 'helpdesk', 'ir.actions.act_window', 46, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(936, 'helpdesk_rating_action', 'helpdesk', 'ir.actions.act_window', 47, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(937, 'helpdesk_tag_view_list', 'helpdesk', 'ir.ui.view', 85, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(938, 'helpdesk_tag_view_form', 'helpdesk', 'ir.ui.view', 86, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(939, 'helpdesk_stage_view_list', 'helpdesk', 'ir.ui.view', 87, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(940, 'helpdesk_stage_view_form', 'helpdesk', 'ir.ui.view', 88, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(941, 'helpdesk_sla_view_list', 'helpdesk', 'ir.ui.view', 89, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(942, 'helpdesk_sla_view_form', 'helpdesk', 'ir.ui.view', 90, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(943, 'helpdesk_tag_assignment_view_form', 'helpdesk', 'ir.ui.view', 91, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(944, 'helpdesk_team_view_search', 'helpdesk', 'ir.ui.view', 92, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(945, 'helpdesk_team_view_kanban', 'helpdesk', 'ir.ui.view', 93, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(946, 'helpdesk_team_view_tree', 'helpdesk', 'ir.ui.view', 94, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(947, 'helpdesk_team_view_form', 'helpdesk', 'ir.ui.view', 95, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(948, 'helpdesk_team_dashboard_action_main', 'helpdesk', 'ir.actions.act_window', 48, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(949, 'helpdesk_team_action', 'helpdesk', 'ir.actions.act_window', 49, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(950, 'helpdesk_stage_action', 'helpdesk', 'ir.actions.act_window', 50, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(951, 'helpdesk_sla_action', 'helpdesk', 'ir.actions.act_window', 51, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(952, 'helpdesk_tag_action', 'helpdesk', 'ir.actions.act_window', 52, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(953, 'menu_helpdesk_root', 'helpdesk', 'ir.ui.menu', 39, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(954, 'helpdesk_menu_team_dashboard', 'helpdesk', 'ir.ui.menu', 40, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(955, 'helpdesk_ticket_menu_main', 'helpdesk', 'ir.ui.menu', 41, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(956, 'helpdesk_ticket_menu_my', 'helpdesk', 'ir.ui.menu', 42, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(957, 'helpdesk_ticket_menu_all', 'helpdesk', 'ir.ui.menu', 43, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(958, 'helpdesk_ticket_report_menu_main', 'helpdesk', 'ir.ui.menu', 44, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(959, 'helpdesk_ticket_report_menu', 'helpdesk', 'ir.ui.menu', 45, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(960, 'helpdesk_ticket_report_menu_sla_analysis', 'helpdesk', 'ir.ui.menu', 46, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(961, 'helpdesk_ticket_report_menu_ratings', 'helpdesk', 'ir.ui.menu', 47, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(962, 'helpdesk_menu_config', 'helpdesk', 'ir.ui.menu', 48, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(963, 'helpdesk_team_menu', 'helpdesk', 'ir.ui.menu', 49, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(964, 'helpdesk_stage_menu', 'helpdesk', 'ir.ui.menu', 50, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(965, 'helpdesk_sla_menu_main', 'helpdesk', 'ir.ui.menu', 51, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(966, 'helpdesk_tag_menu', 'helpdesk', 'ir.ui.menu', 52, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(967, 'document_ticket', 'helpdesk', 'ir.ui.view', 96, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(968, 'helpdesk_tag_assignment_comp_rule', 'helpdesk', 'ir.rule', 38, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(969, 'helpdesk_tag_assignment_visibility_rule', 'helpdesk', 'ir.rule', 39, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(970, 'helpdesk_tag_assignment_manager_rule', 'helpdesk', 'ir.rule', 40, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(971, 'helpdesk_team_comp_rule', 'helpdesk', 'ir.rule', 41, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(972, 'helpdesk_team_visibility_rule', 'helpdesk', 'ir.rule', 42, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(973, 'helpdesk_team_manager_rule', 'helpdesk', 'ir.rule', 43, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(974, 'helpdesk_sla_comp_rule', 'helpdesk', 'ir.rule', 44, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(975, 'helpdesk_sla_visibility_rule', 'helpdesk', 'ir.rule', 45, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(976, 'helpdesk_sla_manager_rule', 'helpdesk', 'ir.rule', 46, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(977, 'helpdesk_sla_status_comp_rule', 'helpdesk', 'ir.rule', 47, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(978, 'helpdesk_sla_status_visibility_rule', 'helpdesk', 'ir.rule', 48, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(979, 'helpdesk_sla_status_manager_rule', 'helpdesk', 'ir.rule', 49, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(980, 'helpdesk_ticket_comp_rule', 'helpdesk', 'ir.rule', 50, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(981, 'helpdesk_ticket_visibility_rule', 'helpdesk', 'ir.rule', 51, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(982, 'helpdesk_ticket_manager_rule', 'helpdesk', 'ir.rule', 52, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(983, 'model_res_partner', 'sale', 'ir.model', 6, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(984, 'model_res_config_settings', 'sale', 'ir.model', 31, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(985, 'model_sale_order_line', 'sale', 'ir.model', 100, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(986, 'model_sale_order', 'sale', 'ir.model', 101, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(987, 'model_sale_order_message', 'sale', 'ir.model', 102, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(988, 'model_sale_order_activity', 'sale', 'ir.model', 103, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(989, 'res_groups_privilege_sales', 'sale', 'res.groups.privilege', 12, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(990, 'group_sale_salesman', 'sale', 'res.groups', 13, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(991, 'group_sale_salesman_all_leads', 'sale', 'res.groups', 14, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(992, 'group_sale_manager', 'sale', 'res.groups', 15, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(993, 'access_sale_order', 'sale', 'ir.model.access', 92, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(994, 'access_sale_order_manager', 'sale', 'ir.model.access', 93, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(995, 'access_sale_order_line', 'sale', 'ir.model.access', 94, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(996, 'access_res_partner_sale_user', 'sale', 'ir.model.access', 95, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(997, 'seq_sale_order', 'sale', 'ir.sequence', 2, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(998, 'view_partner_form_sale', 'sale', 'ir.ui.view', 97, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(999, 'view_partner_list_sale', 'sale', 'ir.ui.view', 98, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1000, 'view_order_form', 'sale', 'ir.ui.view', 99, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1001, 'document_order', 'sale', 'ir.ui.view', 100, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1002, 'view_order_list', 'sale', 'ir.ui.view', 101, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1003, 'view_order_search', 'sale', 'ir.ui.view', 102, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1004, 'view_sale_order_graph', 'sale', 'ir.ui.view', 103, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1005, 'view_sale_order_pivot', 'sale', 'ir.ui.view', 104, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1006, 'res_config_settings_view_form', 'sale', 'ir.ui.view', 105, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1007, 'action_orders', 'sale', 'ir.actions.act_window', 53, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1008, 'menu_sale_root', 'sale', 'ir.ui.menu', 53, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1009, 'menu_orders', 'sale', 'ir.ui.menu', 54, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1010, 'menu_customers', 'sale', 'ir.ui.menu', 55, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1011, 'sale_order_line_comp_rule', 'sale', 'ir.rule', 53, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1012, 'sale_order_line_personal_rule', 'sale', 'ir.rule', 54, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1013, 'sale_order_line_see_all', 'sale', 'ir.rule', 55, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1014, 'sale_order_comp_rule', 'sale', 'ir.rule', 56, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1015, 'sale_order_personal_rule', 'sale', 'ir.rule', 57, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1016, 'sale_order_see_all', 'sale', 'ir.rule', 58, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1017, 'sale_order_confirmed', 'sale', 'ir.rule', 59, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1018, 'model_res_partner', 'loyalty', 'ir.model', 6, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1019, 'model_loyalty_card', 'loyalty', 'ir.model', 104, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1020, 'res_groups_privilege_loyalty', 'loyalty', 'res.groups.privilege', 13, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1021, 'group_loyalty_user', 'loyalty', 'res.groups', 16, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1022, 'group_loyalty_manager', 'loyalty', 'res.groups', 17, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1023, 'access_loyalty_card_user', 'loyalty', 'ir.model.access', 96, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1024, 'access_loyalty_card_manager', 'loyalty', 'ir.model.access', 97, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1025, 'access_res_partner_loyalty_user', 'loyalty', 'ir.model.access', 98, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1026, 'action_cards', 'loyalty', 'ir.actions.act_window', 54, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1027, 'menu_cards', 'loyalty', 'ir.ui.menu', 56, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1028, 'loyalty_card_own_rule', 'loyalty', 'ir.rule', 60, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1029, 'loyalty_card_all_rule', 'loyalty', 'ir.rule', 61, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO ir_module_module VALUES
	(1, 'base', 'What every app builds on: users, roles, companies, contacts, menus and settings', 'What every app builds on: users, roles, companies, contacts, menus and settings', '1.3', 'installed', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', 1, 1),
	(3, 'files', 'kept', 'kept', NULL, 'uninstalled', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', 1, 1),
	(8, 'project_demo', 'Sample projects to try the Project app with, and a way to fill it with a million tasks', 'Sample projects to try the Project app with, and a way to fill it with a million tasks', NULL, 'uninstalled', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', 1, 1),
	(6, 'mail', 'Comments, emails, changes and planned activities on any record', 'Comments, emails, changes and planned activities on any record', '1.0', 'installed', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:58.187263', 1, 1),
	(2, 'contacts', 'People and companies', 'People and companies', '1.0', 'installed', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:58.187263', 1, 1),
	(7, 'project', 'Projects, their tasks and the stages they go through', 'Projects, their tasks and the stages they go through', '1.0', 'installed', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:58.187263', 1, 1),
	(9, 'resource', 'Working hours and closed days', 'Working hours and closed days', '1.0', 'installed', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:58.187263', 1, 1),
	(4, 'helpdesk', 'Tickets from customers, the teams that answer them, time promises and ratings', 'Tickets from customers, the teams that answer them, time promises and ratings', '1.0', 'installed', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:58.187263', 1, 1),
	(10, 'sale', 'Sales orders and customer credit', 'Sales orders and customer credit', '1.0', 'installed', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:58.187263', 1, 1),
	(5, 'loyalty', 'Loyalty cards', 'Loyalty cards', '1.0', 'installed', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO ir_rule VALUES
	(1, 'Rates of every company, and of the companies the user works in', true, 3, '[''|'', (''company_id'', ''='', False), (''company_id'', ''parent_of'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(2, 'Contacts of every company, and of the companies the user works in', true, 6, '[''|'', (''company_ids'', ''='', False), (''company_ids'', ''parent_of'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(3, 'The companies the user works in', true, 7, '[(''id'', ''in'', company_ids)]', true, true, true, true, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(4, 'Every company', true, 7, '[]', true, true, true, true, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(5, 'Users of the companies the user works in', true, 8, '[(''company_ids'', ''in'', company_ids)]', true, true, true, true, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(6, 'Every user', true, 8, '[]', true, true, true, true, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(7, 'Pictures of the companies the user works in', true, 19, '[(''company_id'', ''in'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(8, 'Sequences of every company, and of the companies the user works in', true, 28, '[''|'', (''company_id'', ''='', False), (''company_id'', ''parent_of'', company_ids)]', true, true, true, true, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(9, 'Every sequence', true, 28, '[]', true, true, true, true, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(10, 'Settings of every company, and of the companies the user works in', true, 30, '[''|'', (''company_id'', ''='', False), (''company_id'', ''in'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(11, 'Background jobs the user started', true, 35, '[(''user_id'', ''='', user.id)]', true, true, true, true, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(12, 'Every background job', true, 35, '[]', true, true, true, true, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(13, 'Own filters', true, 38, '[(''user_id'', ''='', user.id)]', true, true, true, true, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(14, 'Every filter', true, 38, '[]', true, true, true, true, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(15, 'Printers of the companies the user works in', true, 53, '[(''company_id'', ''in'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(16, 'Printers the user may print on, and the one their machine is', true, 53, '[''|'', ''|'', (''user_ids'', ''='', False), (''user_ids'', ''='', user.id), (''station_user_id'', ''='', user.id)]', true, true, true, true, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(17, 'Every printer', true, 53, '[]', true, true, true, true, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(18, 'Documents the user sent, and those sent to their machine', true, 54, '[''|'', (''create_uid'', ''='', user.id), (''printer_id.station_user_id'', ''='', user.id)]', true, true, true, true, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(19, 'Every document sent to a printer', true, 54, '[]', true, true, true, true, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(25, 'An inbox is asked for, its entries are not read one by one', true, 62, '[(''id'', ''='', 0)]', true, true, true, true, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(26, 'Permissions are used, nobody reads them', true, 64, '[(''id'', ''='', 0)]', true, true, true, true, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(27, 'The user''s own mailbox', true, 66, '[(''user_id'', ''='', user.id)]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(28, 'Only the letters nobody could place, and those the user sorted', true, 73, '[''|'', ''|'', (''state'', ''='', ''unsorted''), (''state'', ''='', ''aside''), (''sorter_id'', ''='', user.id)]', true, true, true, true, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(29, 'Projects of the companies the user works in, and those of none', true, 81, '[''|'', (''company_id'', ''='', False), (''company_id'', ''in'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(30, 'Projects open to every project user, and those the user is invited to', true, 81, '[''|'', (''privacy_visibility'', ''='', ''employees''), (''member_ids'', ''='', user.id)]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(31, 'Every project', true, 81, '[]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(32, 'Tasks of the companies the user works in, and those of none', true, 82, '[''|'', (''company_id'', ''='', False), (''company_id'', ''in'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(33, 'Tasks of the projects the user sees, and those assigned to them', true, 82, '[''|'', ''|'', (''project_id.privacy_visibility'', ''='', ''employees''), (''project_id.member_ids'', ''='', user.id), (''user_ids'', ''='', user.id)]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(34, 'Every task of every project', true, 82, '[(''project_id'', ''!='', False)]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(35, 'Working hours of the companies the user works in, and those of none', true, 87, '[''|'', (''company_id'', ''='', False), (''company_id'', ''in'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(36, 'Hours of the calendars the user sees', true, 88, '[''|'', (''calendar_id.company_id'', ''='', False), (''calendar_id.company_id'', ''in'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(37, 'Closed days of the calendars the user sees', true, 89, '[''|'', (''calendar_id.company_id'', ''='', False), (''calendar_id.company_id'', ''in'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(38, 'Who takes which tag, in teams of the user''s companies', true, 92, '[(''team_id.company_id'', ''in'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(39, 'Who takes which tag, in the teams the user sees', true, 92, '[''|'', (''team_id.privacy_visibility'', ''='', ''internal''), (''team_id.member_ids'', ''='', user.id)]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(40, 'Who takes which tag, in every team', true, 92, '[]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(41, 'Teams of the companies the user works in', true, 93, '[(''company_id'', ''in'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(42, 'Teams open to every Help Desk user, and those the user is a member of', true, 93, '[''|'', (''privacy_visibility'', ''='', ''internal''), (''member_ids'', ''='', user.id)]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(43, 'Every team', true, 93, '[]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(44, 'Promises of the teams of the user''s companies', true, 94, '[(''team_id.company_id'', ''in'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(45, 'Promises of the teams the user sees', true, 94, '[''|'', (''team_id.privacy_visibility'', ''='', ''internal''), (''team_id.member_ids'', ''='', user.id)]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(46, 'Every promise', true, 94, '[]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(47, 'How tickets of the user''s companies stand', true, 95, '[(''team_id.company_id'', ''in'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(48, 'How the tickets stand that the user sees', true, 95, '[''|'', ''|'', (''team_id.privacy_visibility'', ''='', ''internal''), (''team_id.member_ids'', ''='', user.id), (''user_id'', ''='', user.id)]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(49, 'How every ticket stands', true, 95, '[]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(50, 'Tickets of the companies the user works in', true, 96, '[(''company_id'', ''in'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(51, 'Tickets of the teams the user sees, and those assigned to them', true, 96, '[''|'', ''|'', (''team_id.privacy_visibility'', ''='', ''internal''), (''team_id.member_ids'', ''='', user.id), (''user_id'', ''='', user.id)]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(52, 'Every ticket of every team', true, 96, '[]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(53, 'Lines of orders of the companies the user works in', true, 100, '[(''order_id.company_id'', ''in'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(54, 'Lines of orders where the user is the salesperson, or nobody is', true, 100, '[''|'', (''order_id.user_id'', ''='', user.id), (''order_id.user_id'', ''='', False)]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(55, 'Every order line', true, 100, '[]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(56, 'Orders of the companies the user works in', true, 101, '[(''company_id'', ''in'', company_ids)]', true, true, true, true, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(57, 'Orders where the user is the salesperson, or nobody is', true, 101, '[''|'', (''user_id'', ''='', user.id), (''user_id'', ''='', False)]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(58, 'Every order', true, 101, '[]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(59, 'Confirmed orders', true, 101, '[(''state'', ''='', ''sale'')]', false, true, false, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(60, 'Cards the user handed out', true, 104, '[(''create_uid'', ''='', user.id)]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(61, 'Every card', true, 104, '[]', true, true, true, true, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO ir_sequence VALUES
	(1, 'Helpdesk Ticket', 'helpdesk.ticket', 'standard', true, NULL, NULL, 1, 1, 5, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(2, 'Sales Order', 'sale.order', 'standard', true, 'S', NULL, 1, 1, 5, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO ir_setting VALUES
	(1, 'session_days', 'base', 'database', 'default', NULL, NULL, '7', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(2, 'group_multi_company', 'base', 'database', 'default', NULL, NULL, 'false', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(3, 'group_company_branches', 'base', 'database', 'default', NULL, NULL, 'false', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(4, 'password_minlength', 'base', 'database', 'default', NULL, NULL, '8', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(5, 'unsaved_files_mb', 'base', 'database', 'default', NULL, NULL, '10240', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(6, 'delete_at_once', 'base', 'database', 'default', NULL, NULL, '10000', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(7, 'two_factor_for', 'base', 'database', 'default', NULL, NULL, 'nobody', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(8, 'home_background', 'base', 'company', 'default', NULL, NULL, 'fluid', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(9, 'home_background_picture_id', 'base', 'company', 'default', NULL, NULL, NULL, NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(10, 'home_background_forced', 'base', 'company', 'default', NULL, NULL, 'false', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(11, 'live_screens', 'base', 'database', 'default', NULL, NULL, 'true', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(12, 'database_silent', 'base', 'database', 'default', NULL, NULL, 'false', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(13, 'date_format', 'base', 'company', 'default', NULL, NULL, 'mdy', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(14, 'time_format', 'base', 'company', 'default', NULL, NULL, '12', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(15, 'number_format', 'base', 'company', 'default', NULL, NULL, 'comma_dot', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(16, 'theme', 'base', 'user', 'default', NULL, NULL, 'dark', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(17, 'own_date_format', 'base', 'user', 'default', NULL, NULL, NULL, NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(18, 'own_time_format', 'base', 'user', 'default', NULL, NULL, NULL, NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(19, 'own_number_format', 'base', 'user', 'default', NULL, NULL, NULL, NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(20, 'own_home_background', 'base', 'user', 'default', NULL, NULL, NULL, NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(21, 'own_home_picture_id', 'base', 'user', 'default', NULL, NULL, NULL, NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(22, 'home_fluid_colours', 'base', 'user', 'default', NULL, NULL, 'dreaming', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(23, 'home_fluid_speed', 'base', 'user', 'default', NULL, NULL, 'calm', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(24, 'home_fluid_follows_mouse', 'base', 'user', 'default', NULL, NULL, 'false', NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(25, 'tz', 'base', 'user', 'default', NULL, NULL, NULL, NULL, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(26, 'mail_from', 'mail', 'company', 'default', NULL, NULL, NULL, NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(27, 'notice_address', 'mail', 'database', 'default', NULL, NULL, NULL, NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(28, 'mail_patience', 'mail', 'company', 'default', NULL, NULL, '30', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(29, 'notification_type', 'mail', 'user', 'default', NULL, NULL, 'inbox', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(30, 'signature', 'mail', 'user', 'default', NULL, NULL, NULL, NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(31, 'default_credit', 'sale', 'company', 'default', NULL, NULL, '100', NULL, false, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO ir_ui_menu VALUES
	(1, 'Settings', true, 900, NULL, 'base,static/icon.svg', NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(2, 'General Settings', true, 0, 1, NULL, 'ir.actions.act_window,1', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(3, 'Users', true, 1, 1, NULL, 'ir.actions.act_window,2', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(4, 'Roles', true, 2, 1, NULL, 'ir.actions.act_window,3', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(5, 'Companies', true, 3, 1, NULL, 'ir.actions.act_window,4', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(6, 'Countries', true, 4, 1, NULL, 'ir.actions.act_window,10', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(7, 'Home Screen Pictures', true, 5, 1, NULL, 'ir.actions.act_window,6', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(8, 'Printers', true, 6, 1, NULL, 'ir.actions.act_window,7', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(9, 'Documents to Print', true, 7, 1, NULL, 'ir.actions.act_window,8', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(10, 'Notices', true, 8, 1, NULL, 'ir.actions.act_window,9', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(11, 'Background Jobs', true, 9, 1, NULL, 'ir.actions.act_window,5', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(25, 'Emails to Sort', true, 90, NULL, NULL, 'ir.actions.act_window,30', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(26, 'Contacts', true, 10, NULL, 'contacts,static/icon.svg', NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(27, 'Contacts', true, 1, 26, NULL, 'ir.actions.act_window,32', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(28, 'Configuration', true, 90, 26, NULL, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(29, 'Contact Tags', true, 1, 28, NULL, 'ir.actions.act_window,33', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(30, 'Project', true, 25, NULL, 'project,static/icon.svg', NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(31, 'Projects', true, 1, 30, NULL, 'ir.actions.act_window,37', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(32, 'Tasks', true, 2, 30, NULL, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(33, 'My Tasks', true, 1, 32, NULL, 'ir.actions.act_window,36', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(34, 'All Tasks', true, 2, 32, NULL, 'ir.actions.act_window,35', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(35, 'Configuration', true, 100, 30, NULL, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(36, 'Task Stages', true, 1, 35, NULL, 'ir.actions.act_window,38', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(37, 'Tags', true, 2, 35, NULL, 'ir.actions.act_window,39', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(38, 'Working Hours', true, 20, 1, NULL, 'ir.actions.act_window,40', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(39, 'Helpdesk', true, 60, NULL, 'helpdesk,static/icon.svg', NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(40, 'Overview', true, 10, 39, NULL, 'ir.actions.act_window,48', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(41, 'Tickets', true, 20, 39, NULL, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(42, 'My Tickets', true, 10, 41, NULL, 'ir.actions.act_window,42', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(43, 'All Tickets', true, 20, 41, NULL, 'ir.actions.act_window,43', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(44, 'Reporting', true, 30, 39, NULL, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(45, 'Ticket Analysis', true, 10, 44, NULL, 'ir.actions.act_window,45', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(46, 'Time Promises', true, 20, 44, NULL, 'ir.actions.act_window,46', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(47, 'Customer Ratings', true, 30, 44, NULL, 'ir.actions.act_window,47', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(48, 'Configuration', true, 100, 39, NULL, NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(49, 'Helpdesk Teams', true, 10, 48, NULL, 'ir.actions.act_window,49', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(50, 'Stages', true, 20, 48, NULL, 'ir.actions.act_window,50', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(51, 'Time Promises', true, 30, 48, NULL, 'ir.actions.act_window,51', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(52, 'Tags', true, 40, 48, NULL, 'ir.actions.act_window,52', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(53, 'Sales', true, 20, NULL, 'sale,static/icon.svg', NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(54, 'Orders', true, 1, 53, NULL, 'ir.actions.act_window,53', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(55, 'Customers', true, 2, 53, NULL, 'ir.actions.act_window,32', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(56, 'Loyalty Cards', true, 5, 26, NULL, 'ir.actions.act_window,54', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO ir_ui_menu_group_rel VALUES
	(1, 3),
	(2, 7),
	(6, 7),
	(7, 7),
	(8, 7),
	(9, 7),
	(10, 7),
	(11, 7),
	(25, 8),
	(25, 7),
	(28, 7),
	(30, 9),
	(35, 10),
	(38, 7),
	(39, 11),
	(48, 12),
	(53, 13);
INSERT INTO ir_ui_view VALUES
	(1, 'res.users.form', 'res.users', NULL, 16, 'form', '<form string="User"><sheet><field name="image_1920" class="oe_avatar"/><group><group name="who"><field name="name" placeholder="Ada Lovelace" required="1"/><field name="login" placeholder="ada"/><field name="email" placeholder="name@example.com"/></group><group name="where" groups="base.group_multi_company"><field name="all_companies"/><field name="company_ids" widget="many2many_tags" string="Works in" readonly="all_companies"/><field name="company_id" string="Starts in"/></group></group><notebook><page string="Roles" name="roles"><field name="group_ids" widget="roles" nolabel="1"/><group name="limits" string="Roles that count in some companies only" groups="base.group_multi_company"><field name="role_limit_ids" nolabel="1"><list editable="bottom"><field name="group_id" string="Role"/><field name="company_ids" widget="many2many_tags" string="Counts in"/></list></field></group></page><page string="Password and keys" name="access"><widget name="user_access"/></page></notebook></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(2, 'res.users.list', 'res.users', NULL, 16, 'list', '<list><field name="name"/><field name="login"/><field name="email"/><field name="group_ids" widget="many2many_tags" string="Roles"/><field name="company_ids" widget="many2many_tags" string="Works in" groups="base.group_multi_company"/></list>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(3, 'res.users.search', 'res.users', NULL, 16, 'search', '<search><field name="name"/><field name="login"/><filter name="archived" string="Archived" domain="[(''active'', ''='', False)]"/></search>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(4, 'res.groups.form', 'res.groups', NULL, 16, 'form', '<form string="Role" create="0" delete="0"><sheet><group><group name="what"><field name="full_name"/><field name="comment" string="What it is for" readonly="1"/><field name="implied_ids" widget="many2many_tags" string="Built on" readonly="1"/></group><group name="who"><field name="user_ids" widget="many2many_tags" string="People who hold it"/><field name="session_days"/></group></group><group name="limits" string="People for whom it counts in some companies only" groups="base.group_multi_company"><field name="limit_ids" nolabel="1" readonly="1"><list><field name="user_id"/><field name="company_ids" widget="many2many_tags" string="Counts in"/></list></field></group><separator string="What it may do"/><field name="access_summary" widget="role_rights" nolabel="1"/></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(5, 'res.groups.list', 'res.groups', NULL, 16, 'list', '<list create="0" delete="0"><field name="full_name"/><field name="comment" string="What it is for"/><field name="user_ids" widget="many2many_tags" string="People who hold it"/></list>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(6, 'res.groups.search', 'res.groups', NULL, 16, 'search', '<search><field name="full_name"/><filter name="by_heading" string="App" context="{''group_by'': ''privilege_id''}"/></search>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(7, 'res.company.form', 'res.company', NULL, 16, 'form', '<form string="Company"><sheet><field name="logo" class="oe_avatar"/><group><group name="what"><field name="name" placeholder="e.g. Northwind Ltd"/><field name="parent_id" groups="base.group_company_branches" readonly="id" placeholder="Nobody''s branch"/><field name="currency_id" readonly="parent_id"/><field name="user_ids" widget="many2many_tags" string="Users" placeholder="Nobody works here yet"/></group><group name="address"><field name="street" string="Address" placeholder="Street and number"/><field name="street2" nolabel="1" placeholder="Floor, building"/><field name="zip"/><field name="city"/><field name="state_id" domain="[(''country_id'', ''='', country_id)]"/><field name="country_id"/><field name="phone"/><field name="email"/><field name="vat"/></group></group><notebook><page name="documents" string="Documents"><field name="report_look" widget="document_look" nolabel="1"/><group><group name="look"><field name="primary_color" widget="color"/><field name="secondary_color" widget="color"/><field name="font"/></group><group name="paper"><field name="paper_format"/><field name="paper_width" invisible="paper_format != ''custom''"/><field name="paper_height" invisible="paper_format != ''custom''"/><field name="report_header" placeholder="e.g. Fine boats since 1904"/><field name="report_footer" placeholder="e.g. Bank details, website"/></group></group></page><page name="branches" string="Branches" groups="base.group_company_branches"><field name="child_ids" readonly="1"><list><field name="name"/><field name="user_ids" widget="many2many_tags" string="Users"/></list></field></page></notebook></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(8, 'res.company.list', 'res.company', NULL, 16, 'list', '<list><field name="name"/><field name="parent_id" groups="base.group_company_branches"/><field name="currency_id"/><field name="user_ids" widget="many2many_tags" string="Users"/></list>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(9, 'res.company.search', 'res.company', NULL, 16, 'search', '<search><field name="name"/><filter name="archived" string="Archived" domain="[(''active'', ''='', False)]"/></search>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(10, 'res.config.settings.form', 'res.config.settings', NULL, 16, 'form', '<form string="Settings" class="oe_form_configuration"><app name="general_settings" string="General Settings"><block title="Companies" name="companies_setting_container"><setting id="company_details_settings"><widget name="res_config_company"/></setting><setting id="multi_company"><field name="group_multi_company"/></setting><setting id="company_branches" invisible="not group_multi_company"><field name="group_company_branches"/></setting></block><block title="Users" name="users_setting_container"><setting id="password_minlength"><field name="password_minlength"/></setting><setting id="session_days"><field name="session_days"/></setting><setting id="unsaved_files_mb"><field name="unsaved_files_mb"/></setting><setting id="two_factor_for"><field name="two_factor_for"/></setting></block><block title="Encrypted connections" name="certificate_setting_container"><setting id="certificate" string="Certificate" help="What browsers check before they show the padlock. One bought or given out for the company''s own web address, in place of Strata''s own."><widget name="certificate"/></setting></block><block title="Copies" name="copies_setting_container"><setting id="database_silent"><field name="database_silent"/></setting></block><block title="Screens" name="screens_setting_container"><setting id="live_screens"><field name="live_screens"/></setting><setting id="delete_at_once"><field name="delete_at_once"/></setting></block><block title="Home screen" name="home_setting_container"><setting id="home_background"><field name="home_background"/></setting><setting id="home_background_picture_id"><field name="home_background_picture_id"/></setting><setting id="home_background_forced"><field name="home_background_forced" confirm="Everyone gets the same background and nobody may pick their own. That is boring and no fun. Do it anyway?"/></setting></block><block title="Dates and numbers" name="formats_setting_container"><setting id="date_format"><field name="date_format"/></setting><setting id="time_format"><field name="time_format"/></setting><setting id="number_format"><field name="number_format"/></setting></block></app></form>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(11, 'res.users.settings.form', 'res.users.settings', NULL, 16, 'form', '<form string="Preferences" class="oe_form_configuration"><app name="preferences" string="Preferences"><block title="Look" name="look"><setting id="theme"><field name="theme"/></setting></block><block title="Home screen" name="own_home"><setting id="own_home_background"><field name="own_home_background"/></setting><setting id="own_home_picture_id"><field name="own_home_picture_id"/></setting><setting id="home_fluid_colours"><field name="home_fluid_colours"/></setting><setting id="home_fluid_speed"><field name="home_fluid_speed"/></setting><setting id="home_fluid_follows_mouse"><field name="home_fluid_follows_mouse"/></setting></block><block title="Dates and numbers" name="own_formats"><setting id="own_date_format"><field name="own_date_format"/></setting><setting id="own_time_format"><field name="own_time_format"/></setting><setting id="own_number_format"><field name="own_number_format"/></setting><setting id="tz"><field name="tz" placeholder="America/Chicago"/></setting></block></app></form>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(20, 'ir.printer.form', 'ir.printer', NULL, 16, 'form', '<form string="Printer"><sheet><group><field name="name"/><field name="station_user_id"/><field name="user_ids" widget="many2many_tags"/><field name="last_seen"/><field name="company_id" groups="base.group_multi_company"/></group><separator string="On the machine that prints"/><p>Log in there with the printing account and open Print Station (the address ending in #/print-station) in Chrome or Edge started with --kiosk-printing: what is sent prints at once, without a window.</p></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(12, 'ir.job.form', 'ir.job', NULL, 16, 'form', '<form string="Background Job" create="0" edit="0" delete="0"><header><button name="try_again" string="Try again" type="object" class="btn-primary" invisible="state not in (''failed'', ''stopped'')"/><button name="put_aside" string="Put aside" type="object" invisible="state != ''failed'' or settled"/><button name="stop" string="Stop" type="object" invisible="state not in (''waiting'', ''running'')"/><field name="state" widget="statusbar" statusbar_visible="waiting,running,done"/></header><sheet><h1><field name="name"/></h1><field name="progress" widget="job_progress" nolabel="1"/><group><group><field name="user_id"/><field name="failures"/><field name="nextcall" invisible="state != ''waiting''"/><field name="settled" invisible="1"/></group><group><field name="create_date"/><field name="date_started"/><field name="date_done"/></group></group><field name="problem" invisible="not problem"/><group string="What runs"><field name="model_name"/><field name="method_name"/><field name="cron_id"/></group></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(13, 'ir.job.list', 'ir.job', NULL, 16, 'list', '<list string="Background Jobs" create="0" delete="0" edit="0"><field name="name"/><field name="user_id" widget="many2one_avatar_user"/><field name="create_date"/><field name="progress" widget="job_progress"/><field name="problem"/></list>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(14, 'ir.job.search', 'ir.job', NULL, 16, 'search', '<search><field name="name"/><field name="user_id"/><filter name="look_at" string="Failed, nobody looked yet" domain="[(''state'', ''='', ''failed''), (''settled'', ''='', False)]"/><filter name="failed" string="Failed" domain="[(''state'', ''='', ''failed'')]"/><filter name="going" string="Waiting or running" domain="[(''state'', ''in'', (''waiting'', ''running''))]"/><separator/><filter name="people" string="Started by people" domain="[(''user_id'', ''!='', False)]"/><group><filter name="by_state" string="State" context="{''group_by'': ''state''}"/><filter name="by_user" string="Started by" context="{''group_by'': ''user_id''}"/></group></search>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(15, 'res.country.form', 'res.country', NULL, 16, 'form', '<form string="Country"><sheet><group><field name="name"/><field name="code"/><field name="zip_place"/></group><field name="state_ids"><list editable="bottom"><field name="code"/><field name="name"/></list></field></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(16, 'res.country.list', 'res.country', NULL, 16, 'list', '<list><field name="name"/><field name="code"/><field name="zip_place"/></list>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(17, 'res.company.background.list', 'res.company.background', NULL, 16, 'list', '<list><field name="image"/><field name="name"/><field name="company_id" groups="base.group_multi_company"/></list>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(18, 'res.company.background.form', 'res.company.background', NULL, 16, 'form', '<form string="Home Screen Picture"><sheet><group><field name="name"/><field name="image"/><field name="company_id" groups="base.group_multi_company"/></group></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(19, 'ir.printer.list', 'ir.printer', NULL, 16, 'list', '<list><field name="name"/><field name="station_user_id"/><field name="last_seen"/><field name="company_id" groups="base.group_multi_company"/></list>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(21, 'ir.printer.job.list', 'ir.printer.job', NULL, 16, 'list', '<list create="0" edit="0"><field name="name"/><field name="printer_id"/><field name="create_uid" string="Sent by"/><field name="create_date" string="Sent on"/></list>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(22, 'ir.notice.list', 'ir.notice', NULL, 16, 'list', '<list create="0"><field name="last_date"/><field name="kind"/><field name="name"/><field name="times"/><field name="done"/></list>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(23, 'ir.notice.form', 'ir.notice', NULL, 16, 'form', '<form create="0"><sheet><group><field name="name"/><field name="kind"/><field name="key"/><field name="times"/><field name="create_date" string="First time"/><field name="last_date"/><field name="done"/></group></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(24, 'ir.notice.search', 'ir.notice', NULL, 16, 'search', '<search><field name="name"/><filter name="open" string="Not seen to" domain="[(''done'', ''='', False)]"/><filter name="by_kind" string="Kind" context="{''group_by'': ''kind''}"/></search>', NULL, NULL, true, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(25, 'ir.mail_server.form', 'ir.mail_server', NULL, 16, 'form', '<form string="Mail Server"><header><button name="action_sign_in" string="Sign in" type="object" class="oe_highlight" invisible="not provider_id"/><button name="test_smtp_connection" string="Try it" type="object"/></header><sheet><group><group name="where" string="Server"><field name="name" placeholder="Our mail server"/><field name="smtp_host" placeholder="smtp.example.com"/><field name="smtp_encryption"/><field name="smtp_port"/></group><group name="login" string="Login"><field name="provider_id"/><field name="signed_in" invisible="not provider_id"/><field name="smtp_user" placeholder="mail@example.com"/><field name="has_password" invisible="1"/><field name="smtp_pass" invisible="provider_id" widget="password" options="{''kept'': ''has_password''}"/></group><group name="use" string="Use"><field name="from_filter" placeholder="example.com"/><field name="for_people"/><field name="sequence"/><field name="active"/></group><group name="trust" string="Own certificate"><field name="smtp_certificate"/></group></group></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(26, 'ir.mail_server.list', 'ir.mail_server', NULL, 16, 'list', '<list><field name="sequence"/><field name="name"/><field name="smtp_host"/><field name="smtp_user"/><field name="from_filter"/><field name="for_people"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(27, 'mail.mail.form', 'mail.mail', NULL, 16, 'form', '<form string="Email" create="0" edit="0"><header><button name="retry" string="Try again" type="object" invisible="state != ''exception''"/><field name="state" widget="statusbar"/></header><sheet><group><group name="who"><field name="from_name"/><field name="email_from"/><field name="to_name"/><field name="email_to"/><field name="reply_to"/></group><group name="when"><field name="kind"/><field name="send_at"/><field name="tries"/></group></group><group><field name="failure_reason"/></group></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(28, 'mail.mail.list', 'mail.mail', NULL, 16, 'list', '<list create="0"><field name="send_at"/><field name="email_from"/><field name="email_to"/><field name="kind"/><field name="state" decoration-danger="state == ''exception''" decoration-success="state == ''sent''" widget="badge"/><field name="failure_reason"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(29, 'mail.mail.search', 'mail.mail', NULL, 16, 'search', '<search><field name="email_to"/><field name="email_from"/><filter name="waiting" string="Waiting" domain="[(''state'', ''='', ''outgoing'')]"/><filter name="failed" string="Not sent" domain="[(''state'', ''='', ''exception'')]"/></search>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(89, 'helpdesk.sla.list', 'helpdesk.sla', NULL, 16, 'list', '<list><field name="name"/><field name="team_id"/><field name="priority" widget="priority"/><field name="tag_ids" widget="many2many_tags"/><field name="stage_id"/><field name="time" widget="float_time"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(30, 'mail.provider.form', 'mail.provider', NULL, 16, 'form', '<form string="Mail Provider"><sheet><group><group name="strata" string="Strata there"><field name="name"/><field name="redirect"/><field name="client_id"/><field name="has_secret" invisible="1"/><field name="client_secret" widget="password" options="{''kept'': ''has_secret''}"/></group><group name="servers" string="Its servers"><field name="smtp_host"/><field name="smtp_encryption"/><field name="imap_host"/></group><group name="how" string="How to register"><field name="steps" nolabel="1" invisible="not steps"/></group><group name="addresses" string="Addresses"><field name="authorize_url"/><field name="token_url"/><field name="scopes"/><field name="extra"/><field name="certificate"/></group></group></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(31, 'mail.provider.list', 'mail.provider', NULL, 16, 'list', '<list><field name="name"/><field name="client_id"/><field name="has_secret"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(32, 'res.users.settings.form.mail', 'res.users.settings', NULL, 16, NULL, '<xpath expr="//app[@name=''preferences'']" position="inside"><block title="Messages" name="messages"><setting id="notification_type"><field name="notification_type"/></setting><setting id="signature"><field name="signature"/></setting><setting id="own_mailbox" string="Own mailbox" help="Messages to customers go out from your own address instead of the company''s."><widget name="own_mailbox"/></setting></block></xpath>', 11, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(33, 'fetchmail.server.form', 'fetchmail.server', NULL, 16, 'form', '<form string="Mailbox"><header><button name="action_sign_in" string="Sign in" type="object" class="oe_highlight" invisible="not provider_id"/><button name="test_connection" string="Try it" type="object"/></header><sheet><group><group name="where" string="Server"><field name="name" placeholder="Our mailbox"/><field name="email" placeholder="mail@example.com"/><field name="server" placeholder="imap.example.com"/><field name="encryption"/><field name="port"/></group><group name="login" string="Login"><field name="provider_id"/><field name="signed_in" invisible="not provider_id"/><field name="user" placeholder="mail@example.com"/><field name="has_password" invisible="1"/><field name="password" invisible="provider_id" widget="password" options="{''kept'': ''has_password''}"/></group><group name="seen" string="How it goes"><field name="date"/><field name="error_message"/><field name="note" invisible="not note"/><field name="active"/></group><group name="trust" string="Own certificate"><field name="certificate"/></group></group></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(34, 'fetchmail.server.list', 'fetchmail.server', NULL, 16, 'list', '<list><field name="name"/><field name="email"/><field name="server"/><field name="date"/><field name="error_message" decoration-danger="error_message"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(35, 'mail.alias.form', 'mail.alias', NULL, 16, 'form', '<form string="Email Address"><sheet><group><field name="alias_name" placeholder="support@example.com"/><field name="alias_model"/><field name="company_id"/></group></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(36, 'mail.alias.list', 'mail.alias', NULL, 16, 'list', '<list><field name="alias_name"/><field name="alias_model"/><field name="company_id"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(43, 'res.config.settings.form.mail', 'res.config.settings', NULL, 16, NULL, '<xpath expr="//form" position="inside"><app name="mail" string="Email"><block title="Email" name="mail_setting_container"><setting id="mail_from"><field name="mail_from" placeholder="mail@example.com"/></setting><setting id="mail_patience"><field name="mail_patience"/></setting><setting id="notice_address"><field name="notice_address" placeholder="it@example.com"/></setting></block><block title="Email screens" name="mail_screens_setting_container"><setting id="mail_servers_link"><button name="26" string="Mail Servers" type="action"/></setting><setting id="mail_mail_link"><button name="27" string="Emails" type="action"/></setting><setting id="fetchmail_server_link"><button name="28" string="Incoming Mailboxes" type="action"/></setting><setting id="mail_template_link"><button name="31" string="Email Texts" type="action"/></setting><setting id="mail_alias_link"><button name="29" string="Email Addresses" type="action"/></setting><setting id="mail_provider_link"><button name="25" string="Mail Providers" type="action"/></setting></block></app></xpath>', 10, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(37, 'mail.received.form', 'mail.received', NULL, 16, 'form', '<form string="Email to sort" create="0"><header><button name="action_place" string="Put it there" type="object" class="oe_highlight" invisible="not target_id or state not in (''unsorted'', ''aside'')"/><button name="action_make" string="Make it" type="object" class="oe_highlight" invisible="not new_kind or state not in (''unsorted'', ''aside'')"/><button name="action_return" string="Send it back" type="object" invisible="state not in (''unsorted'', ''aside'')" confirm="The sender is told that nobody reads what comes to this address. Go on?"/><button name="action_put_aside" string="Put aside" type="object" invisible="state != ''unsorted''"/><field name="state" widget="statusbar"/></header><sheet><h1><field name="subject"/></h1><group><group name="who"><field name="from_name"/><field name="email_from"/><field name="email_to"/><field name="create_date" string="Came on"/></group><group name="where" string="Where it belongs"><field name="target_id" readonly="state not in (''unsorted'', ''aside'')"/><field name="new_kind" invisible="state not in (''unsorted'', ''aside'')"/><field name="reason" invisible="not reason"/></group></group><field name="body" nolabel="1"/><group><field name="attachment_ids" invisible="not attachment_ids"/><field name="earlier" invisible="not earlier"/></group></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(38, 'mail.received.list', 'mail.received', NULL, 16, 'list', '<list create="0"><field name="create_date" string="Came on"/><field name="from_name"/><field name="email_from"/><field name="subject"/><field name="reason"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(39, 'mail.received.search', 'mail.received', NULL, 16, 'search', '<search><field name="subject"/><field name="email_from"/><filter name="to_sort" string="To sort" domain="[(''state'', ''='', ''unsorted'')]"/><filter name="aside" string="Put aside" domain="[(''state'', ''='', ''aside'')]"/></search>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(40, 'mail.template.form', 'mail.template', NULL, 16, 'form', '<form string="Email Text"><sheet><group><field name="name" placeholder="Thank you for your order"/><field name="model"/><field name="active"/></group><notebook><page string="Text" name="text"><group><field name="subject" widget="letter_text"/><field name="body" widget="letter_text"/></group><separator string="As it reads on the latest record"/><field name="example" nolabel="1" widget="letter_example"/></page><page string="In other languages" name="others"><field name="other_ids"><list editable="bottom"><field name="lang" widget="language"/><field name="subject" widget="letter_text"/><field name="body" widget="letter_text"/></list></field></page></notebook></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(41, 'mail.template.list', 'mail.template', NULL, 16, 'list', '<list><field name="name"/><field name="model"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(42, 'mail.template.other.form', 'mail.template.other', NULL, 16, 'form', '<form string="Email Text"><sheet><group><field name="template_id" readonly="1"/><field name="model" invisible="1"/><field name="lang" widget="language"/><field name="subject" widget="letter_text"/><field name="body" widget="letter_text"/></group></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(44, 'res.partner.form', 'res.partner', NULL, 16, 'form', '<form string="Contact"><sheet><field name="image_1920" class="oe_avatar"/><group><group name="main"><field name="name" placeholder="e.g. Ada Lovelace" required="type == ''contact''"/><field name="kind"/><field name="parent_id"/><field name="type"/><field name="street" string="Address" placeholder="Street and number"/><field name="street2" nolabel="1" placeholder="Floor, building"/><field name="zip"/><field name="city"/><field name="state_id" domain="[(''country_id'', ''='', country_id)]"/><field name="country_id"/></group><group name="contact"><field name="email" placeholder="name@example.com"/><field name="phone"/><field name="vat"/><field name="lang" widget="language"/><field name="tag_ids" widget="many2many_tags"/><field name="company_ids" widget="many2many_tags" placeholder="Every company" groups="base.group_multi_company"/></group></group></sheet><chatter/></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(45, 'res.partner.kanban', 'res.partner', NULL, 16, 'kanban', '<kanban><card><div class="card-person"><field name="image_1920" widget="avatar"/><div><field name="name" class="card-name"/><field name="email" class="muted"/><field name="phone" class="muted"/></div></div><field name="tag_ids" widget="many2many_tags"/></card></kanban>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(46, 'res.partner.list', 'res.partner', NULL, 16, 'list', '<list><field name="image_1920" widget="avatar" nolabel="1"/><field name="name"/><field name="email"/><field name="phone"/><field name="kind"/><field name="tag_ids" widget="many2many_tags"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(47, 'res.partner.search', 'res.partner', NULL, 16, 'search', '<search><field name="name"/><field name="email"/><filter name="people" string="People" domain="[(''kind'', ''='', ''person'')]"/><filter name="companies" string="Companies" domain="[(''kind'', ''='', ''company'')]"/><filter name="group_kind" string="Kind" context="{''group_by'': ''kind''}"/></search>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(48, 'res.partner.tag.list', 'res.partner.tag', NULL, 16, 'list', '<list editable="bottom"><field name="name"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(49, 'res.partner.document', 'res.partner', NULL, 16, 'document', '<document string="Contact Card"><title string="Contact Card"><field name="name"/></title><group><field name="street" string="Address"/><field name="street2" string="Address line 2"/><field name="zip"/><field name="city"/><field name="state_id"/><field name="country_id"/></group><group><field name="email"/><field name="phone"/><field name="parent_id" string="Company"/><field name="tag_ids"/></group></document>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(50, 'project.task.type.form', 'project.task.type', NULL, 16, 'form', '<form string="Task Stage"><sheet><group><group><field name="name"/><field name="fold"/><field name="sequence"/></group><group><field name="project_ids" widget="many2many_tags"/></group></group></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(51, 'project.task.type.list', 'project.task.type', NULL, 16, 'list', '<list><field name="name"/><field name="sequence"/><field name="fold"/><field name="project_ids" widget="many2many_tags"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(52, 'project.tags.list', 'project.tags', NULL, 16, 'list', '<list editable="bottom"><field name="name"/><field name="color" widget="color_picker"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(53, 'project.tags.form', 'project.tags', NULL, 16, 'form', '<form string="Tags"><sheet><group><field name="name"/><field name="color" widget="color_picker"/></group></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(65, 'project.project.list', 'project.project', NULL, 16, 'list', '<list><field name="name"/><field name="partner_id"/><field name="user_id"/><field name="date_start"/><field name="date"/><field name="privacy_visibility"/><field name="company_id" groups="base.group_multi_company"/><field name="open_task_count"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(54, 'project.task.search', 'project.task', NULL, 16, 'search', '<search><field name="name"/><filter name="my_tasks" string="My Tasks" domain="[(''user_ids'', ''in'', uid)]"/><filter name="unassigned" string="Unassigned" domain="[(''user_ids'', ''='', False)]"/><separator/><filter name="open_tasks" string="Open Tasks" domain="[(''state'', ''not in'', [''1_done'', ''1_canceled''])]"/><filter name="closed_tasks" string="Closed Tasks" domain="[(''state'', ''in'', [''1_done'', ''1_canceled''])]"/><separator/><filter name="late" string="Late Tasks" domain="[(''date_deadline'', ''&lt;'', ''now''), (''state'', ''not in'', [''1_done'', ''1_canceled''])]"/><filter name="urgent" string="Urgent" domain="[(''priority'', ''='', ''3'')]"/><separator/><filter name="archived" string="Archived" domain="[(''active'', ''='', False)]"/><filter name="stage" string="Stage" context="{''group_by'': ''stage_id''}"/><filter name="state" string="Status" context="{''group_by'': ''state''}"/><filter name="project" string="Project" context="{''group_by'': ''project_id''}"/><filter name="priority" string="Priority" context="{''group_by'': ''priority''}"/><filter name="customer" string="Customer" context="{''group_by'': ''partner_id''}"/><filter name="date_deadline" string="Deadline" context="{''group_by'': ''date_deadline:month''}"/></search>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(55, 'project.task.kanban', 'project.task', NULL, 16, 'kanban', '<kanban default_group_by="stage_id" highlight_color="color"><field name="color"/><progressbar field="state" colors="{&quot;1_done&quot;: &quot;success&quot;, &quot;03_approved&quot;: &quot;success-light&quot;, &quot;02_changes_requested&quot;: &quot;warning&quot;, &quot;04_waiting_normal&quot;: &quot;info&quot;, &quot;1_canceled&quot;: &quot;danger&quot;}"/><menu><field name="color" widget="kanban_color_picker"/></menu><card><field name="displayed_image_id" widget="attachment_image"/><field name="name" class="card-name"/><field name="project_id" class="muted" invisible="context.get(''default_project_id'')"/><field name="partner_id" class="muted"/><field name="tag_ids" widget="many2many_tags"/><footer><field name="priority" widget="priority"/><field name="date_deadline" widget="remaining_days" invisible="state in (''1_done'', ''1_canceled'')"/><field name="activity_date_deadline" widget="next_activity"/><div class="ms-auto"><field name="user_ids" widget="many2many_avatar_user"/><field name="state" widget="project_task_state_selection"/></div></footer></card></kanban>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(56, 'project.task.list', 'project.task', NULL, 16, 'list', '<list><field name="priority" widget="priority"/><field name="name"/><field name="project_id"/><field name="user_ids" widget="many2many_avatar_user"/><field name="date_deadline" widget="remaining_days"/><field name="activity_date_deadline" widget="next_activity"/><field name="tag_ids" widget="many2many_tags"/><field name="allocated_hours" sum="Total"/><field name="stage_id"/><field name="state"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(84, 'helpdesk.sla.status.pivot', 'helpdesk.sla.status', NULL, 16, 'pivot', '<pivot string="Time Promises"><field name="sla_id" type="row"/><field name="status" type="col"/></pivot>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(57, 'project.task.form', 'project.task', NULL, 16, 'form', '<form string="Task"><header><field name="stage_id" widget="statusbar" domain="[(''project_ids'', ''='', project_id)]" options="{''clickable'': ''1''}" invisible="not project_id"/></header><sheet><h1><field name="name" placeholder="Task Title..."/></h1><group><group name="main"><field name="project_id"/><field name="user_ids" widget="many2many_tags"/><field name="state"/><field name="priority" widget="priority"/></group><group name="plan"><field name="partner_id"/><field name="about_id"/><field name="planned_date_begin"/><field name="date_deadline"/><field name="allocated_hours"/><field name="date_end" invisible="not date_end"/><field name="tag_ids" widget="many2many_tags"/></group></group><notebook><page string="Description" name="description"><field name="description"/></page><page string="Sub-tasks" name="sub_tasks"><field name="child_ids"><list editable="bottom"><field name="name"/><field name="date_deadline"/><field name="state"/></list></field></page><page string="Blocked By" name="dependencies"><field name="depend_on_ids" widget="many2many_tags"/></page></notebook></sheet><chatter/></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(58, 'project.task.calendar', 'project.task', NULL, 16, 'calendar', '<calendar string="Tasks" date_start="planned_date_begin" date_stop="date_deadline" color="project_id" mode="month"><field name="project_id" invisible="context.get(''default_project_id'', False)"/><field name="user_ids" widget="many2many_avatar_user"/><field name="priority" widget="priority"/><field name="stage_id"/><field name="state" widget="project_task_state_selection"/><field name="tag_ids" widget="many2many_tags"/><field name="partner_id"/><field name="allocated_hours"/></calendar>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(59, 'project.task.gantt', 'project.task', NULL, 16, 'gantt', '<gantt string="Tasks" date_start="planned_date_begin" date_stop="date_deadline" color="project_id" default_scale="month" default_group_by="user_ids" dependency_field="depend_on_ids" dependency_inverted_field="dependent_ids"><field name="project_id" invisible="context.get(''default_project_id'', False)"/><field name="user_ids" widget="many2many_avatar_user"/><field name="priority" widget="priority"/><field name="stage_id"/><field name="state" widget="project_task_state_selection"/><field name="tag_ids" widget="many2many_tags"/><field name="partner_id"/><field name="allocated_hours"/></gantt>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(60, 'project.task.activity', 'project.task', NULL, 16, 'activity', '<activity string="Tasks"><field name="project_id"/></activity>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(61, 'project.task.graph', 'project.task', NULL, 16, 'graph', '<graph string="Tasks"><field name="project_id" invisible="context.get(''default_project_id'', False)"/><field name="stage_id"/></graph>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(62, 'project.task.pivot', 'project.task', NULL, 16, 'pivot', '<pivot string="Tasks"><field name="project_id" type="row"/><field name="stage_id" type="col"/><field name="allocated_hours" type="measure"/></pivot>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(63, 'project.project.search', 'project.project', NULL, 16, 'search', '<search><field name="name"/><filter name="own_projects" string="My Projects" domain="[(''user_id'', ''='', uid)]"/><filter name="late" string="Late" domain="[(''date'', ''&lt;'', ''today'')]"/><filter name="archived" string="Archived" domain="[(''active'', ''='', False)]"/><filter name="manager" string="Project Manager" context="{''group_by'': ''user_id''}"/><filter name="customer" string="Customer" context="{''group_by'': ''partner_id''}"/></search>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(64, 'project.project.kanban', 'project.project', NULL, 16, 'kanban', '<kanban highlight_color="color" type="action" action="34"><field name="color"/><menu><a type="open">Settings</a><field name="color" widget="kanban_color_picker"/></menu><card><field name="name" class="card-name"/><field name="partner_id" class="muted"/><field name="date" widget="remaining_days"/><field name="tag_ids" widget="many2many_tags"/><footer><span><field name="open_task_count"/> open of <field name="task_count"/></span><div class="ms-auto"><field name="user_id" widget="many2one_avatar_user"/></div></footer></card></kanban>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(85, 'helpdesk.tag.list', 'helpdesk.tag', NULL, 16, 'list', '<list editable="bottom"><field name="name"/><field name="color" widget="color_picker"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(66, 'project.project.form', 'project.project', NULL, 16, 'form', '<form string="Project"><header><button name="34" string="Tasks" type="action" class="btn-primary"/></header><sheet><h1><field name="name" placeholder="e.g. Office Party"/></h1><group><group name="main"><field name="partner_id"/><field name="user_id"/><field name="tag_ids" widget="many2many_tags"/><field name="company_id" groups="base.group_multi_company"/></group><group name="plan"><field name="date_start"/><field name="date"/><field name="open_task_count"/></group></group><notebook><page string="Description" name="description"><field name="description"/></page><page string="Settings" name="settings"><group><group string="Visibility"><field name="privacy_visibility"/><field name="member_ids" widget="many2many_tags" invisible="privacy_visibility != ''followers''"/></group><group string="Board"><field name="type_ids" widget="many2many_tags"/></group></group></page></notebook></sheet><chatter/></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(67, 'project.project.calendar', 'project.project', NULL, 16, 'calendar', '<calendar string="Projects" date_start="date_start" date_stop="date" color="color" mode="month" scales="month,year"><field name="user_id" widget="many2one_avatar_user"/><field name="partner_id"/><field name="open_task_count"/></calendar>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(68, 'project.project.gantt', 'project.project', NULL, 16, 'gantt', '<gantt string="Projects" date_start="date_start" date_stop="date" color="color" default_scale="quarter"><field name="user_id" widget="many2one_avatar_user"/><field name="partner_id"/><field name="open_task_count"/></gantt>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(69, 'project.task.document', 'project.task', NULL, 16, 'document', '<document string="Task Sheet"><title string="Task Sheet"><field name="name"/></title><group><field name="project_id"/><field name="user_ids"/><field name="date_deadline"/><field name="stage_id"/><field name="tag_ids"/></group><field name="description"/></document>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(70, 'resource.calendar.form', 'resource.calendar', NULL, 16, 'form', '<form string="Working Hours"><sheet><h1><field name="name" placeholder="e.g. Standard 40 hours/week"/></h1><group><group name="what"><field name="tz" placeholder="America/Chicago"/><field name="hours_per_week" widget="float_time"/></group><group name="whose"><field name="company_id" groups="base.group_multi_company" placeholder="Every company"/></group></group><notebook><page string="Hours" name="hours"><field name="attendance_ids"><list editable="bottom"><field name="dayofweek"/><field name="hour_from" widget="float_time"/><field name="hour_to" widget="float_time"/></list></field></page><page string="Closed" name="closed"><field name="leave_ids"><list editable="bottom"><field name="name" placeholder="e.g. Christmas"/><field name="date_from"/><field name="date_to"/></list></field></page></notebook></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(71, 'resource.calendar.list', 'resource.calendar', NULL, 16, 'list', '<list><field name="name"/><field name="hours_per_week" widget="float_time"/><field name="tz"/><field name="company_id" groups="base.group_multi_company"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(72, 'res.company.form.resource', 'res.company', NULL, 16, NULL, '<xpath expr="//group[@name=''what'']" position="inside"><field name="resource_calendar_id"/></xpath>', 7, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(86, 'helpdesk.tag.form', 'helpdesk.tag', NULL, 16, 'form', '<form string="Tags"><sheet><group><field name="name"/><field name="color" widget="color_picker"/></group></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(73, 'helpdesk.ticket.search', 'helpdesk.ticket', NULL, 16, 'search', '<search><field name="name"/><field name="ticket_ref"/><field name="partner_id"/><field name="partner_email"/><filter name="my_ticket" string="My Tickets" domain="[(''user_id'', ''='', uid)]"/><filter name="unassigned" string="Unassigned" domain="[(''user_id'', ''='', False)]"/><separator/><filter name="is_open" string="Open" domain="[(''stage_id.fold'', ''='', False)]"/><filter name="is_close" string="Closed" domain="[(''stage_id.fold'', ''='', True)]"/><separator/><filter name="urgent_priority" string="Urgent" domain="[(''priority'', ''='', ''3'')]"/><filter name="sla_failed" string="Late" domain="[(''sla_state'', ''='', ''failed'')]"/><separator/><filter name="rated_bad" string="Dissatisfied" domain="[(''rating'', ''='', ''bad'')]"/><separator/><filter name="archived" string="Archived" domain="[(''active'', ''='', False)]"/><filter name="stage" string="Stage" context="{''group_by'': ''stage_id''}"/><filter name="team" string="Team" context="{''group_by'': ''team_id''}"/><filter name="user" string="Assigned to" context="{''group_by'': ''user_id''}"/><filter name="priority" string="Priority" context="{''group_by'': ''priority''}"/><filter name="partner" string="Customer" context="{''group_by'': ''partner_id''}"/><filter name="rating" string="Rating" context="{''group_by'': ''rating''}"/><filter name="opened_on" string="Came on" context="{''group_by'': ''opened_on:month''}"/></search>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(74, 'helpdesk.ticket.kanban', 'helpdesk.ticket', NULL, 16, 'kanban', '<kanban default_group_by="stage_id" highlight_color="color"><field name="color"/><progressbar field="sla_state" colors="{&quot;reached&quot;: &quot;success&quot;, &quot;ongoing&quot;: &quot;info&quot;, &quot;failed&quot;: &quot;danger&quot;}"/><menu><field name="color" widget="kanban_color_picker"/></menu><card><field name="name" class="card-name"/><span class="muted"><field name="ticket_ref"/></span><field name="team_id" class="muted" invisible="context.get(''default_team_id'')"/><field name="partner_id" class="muted" invisible="not partner_id"/><field name="partner_name" class="muted" invisible="partner_id"/><field name="tag_ids" widget="many2many_tags"/><footer><field name="priority" widget="priority"/><field name="sla_deadline" widget="remaining_days" invisible="not sla_deadline"/><field name="activity_date_deadline" widget="next_activity"/><div class="ms-auto"><field name="rating" invisible="not rating"/><field name="user_id" widget="many2one_avatar_user"/></div></footer></card></kanban>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(75, 'helpdesk.ticket.list', 'helpdesk.ticket', NULL, 16, 'list', '<list><field name="priority" widget="priority"/><field name="ticket_ref"/><field name="name"/><field name="team_id"/><field name="user_id" widget="many2one_avatar_user"/><field name="partner_id"/><field name="partner_email"/><field name="opened_on"/><field name="sla_deadline" widget="remaining_days"/><field name="sla_state"/><field name="activity_date_deadline" widget="next_activity"/><field name="tag_ids" widget="many2many_tags"/><field name="stage_id"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(87, 'helpdesk.stage.list', 'helpdesk.stage', NULL, 16, 'list', '<list><field name="name"/><field name="sequence"/><field name="fold"/><field name="template_id"/><field name="team_ids" widget="many2many_tags"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(88, 'helpdesk.stage.form', 'helpdesk.stage', NULL, 16, 'form', '<form string="Ticket Stage"><sheet><group><group><field name="name"/><field name="sequence"/><field name="fold"/></group><group><field name="team_ids" widget="many2many_tags"/><field name="template_id" domain="[(''model'', ''='', ''helpdesk.ticket'')]"/><field name="asks_rating" invisible="not template_id"/></group></group></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(76, 'helpdesk.ticket.form', 'helpdesk.ticket', NULL, 16, 'form', '<form string="Ticket"><header><button name="assign_to_me" type="object" string="Assign to me" class="btn-primary" invisible="user_id"/><field name="stage_id" widget="statusbar" domain="[(''team_ids'', ''='', team_id)]" options="{''clickable'': ''1''}"/></header><sheet><h1><field name="name" placeholder="What is it about?"/></h1><group><group name="main"><field name="ticket_ref" invisible="not ticket_ref"/><field name="team_id"/><field name="user_id"/><field name="priority" widget="priority"/><field name="tag_ids" widget="many2many_tags"/></group><group name="customer"><field name="partner_id"/><field name="partner_name"/><field name="partner_email"/><field name="sla_deadline" widget="remaining_days" invisible="not sla_deadline"/><field name="sla_state" invisible="not sla_state"/></group></group><notebook><page string="Description" name="description"><field name="description"/></page><page string="Time Promises" name="sla" invisible="not sla_state"><field name="sla_status_ids" readonly="1"><list><field name="sla_id"/><field name="deadline"/><field name="reached_datetime"/><field name="status"/></list></field></page><page string="Times" name="times" invisible="not opened_on"><group><group><field name="opened_on"/><field name="assign_date"/><field name="first_response_date"/><field name="close_date"/><field name="date_last_stage_update"/></group><group string="Working Hours"><field name="assign_hours" widget="float_time"/><field name="first_response_hours" widget="float_time"/><field name="close_hours" widget="float_time"/></group></group></page><page string="Rating" name="rating" invisible="not rating"><group><field name="rating"/><field name="rating_text"/><field name="rating_date"/></group></page></notebook></sheet><chatter/></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(77, 'helpdesk.ticket.calendar', 'helpdesk.ticket', NULL, 16, 'calendar', '<calendar string="Tickets" date_start="sla_deadline" color="user_id" mode="month" quick_create="0"><field name="user_id"/><field name="priority" widget="priority"/><field name="stage_id"/><field name="partner_id"/></calendar>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(78, 'helpdesk.ticket.activity', 'helpdesk.ticket', NULL, 16, 'activity', '<activity string="Tickets"><field name="team_id"/></activity>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(79, 'helpdesk.ticket.graph', 'helpdesk.ticket', NULL, 16, 'graph', '<graph string="Tickets"><field name="opened_on" interval="week"/><field name="team_id"/></graph>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(80, 'helpdesk.ticket.pivot', 'helpdesk.ticket', NULL, 16, 'pivot', '<pivot string="Tickets"><field name="user_id" type="row"/><field name="stage_id" type="col"/></pivot>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(81, 'helpdesk.sla.status.search', 'helpdesk.sla.status', NULL, 16, 'search', '<search><field name="sla_id"/><filter name="failed" string="Broken" domain="[(''status'', ''='', ''failed'')]"/><filter name="reached" string="Kept" domain="[(''status'', ''='', ''reached'')]"/><filter name="status" string="Status" context="{''group_by'': ''status''}"/><filter name="team" string="Team" context="{''group_by'': ''team_id''}"/><filter name="promise" string="Promise" context="{''group_by'': ''sla_id''}"/></search>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(82, 'helpdesk.sla.status.list', 'helpdesk.sla.status', NULL, 16, 'list', '<list create="0" edit="0"><field name="ticket_id"/><field name="sla_id"/><field name="team_id"/><field name="user_id" widget="many2one_avatar_user"/><field name="deadline"/><field name="reached_datetime"/><field name="status"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(83, 'helpdesk.sla.status.graph', 'helpdesk.sla.status', NULL, 16, 'graph', '<graph string="Time Promises"><field name="team_id"/><field name="status"/></graph>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(90, 'helpdesk.sla.form', 'helpdesk.sla', NULL, 16, 'form', '<form string="Time Promise"><sheet><h1><field name="name" placeholder="Urgent tickets are solved the same day"/></h1><group><group string="For Tickets"><field name="team_id"/><field name="priority" widget="priority"/><field name="tag_ids" widget="many2many_tags"/><field name="partner_ids" widget="many2many_tags"/><field name="active"/></group><group string="Promise"><field name="stage_id" domain="[(''team_ids'', ''='', team_id)]"/><field name="time" widget="float_time"/><field name="exclude_stage_ids" widget="many2many_tags" domain="[(''team_ids'', ''='', team_id)]"/></group></group></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(91, 'helpdesk.tag.assignment.form', 'helpdesk.tag.assignment', NULL, 16, 'form', '<form string="Who takes a Tag"><sheet><group><field name="team_id"/><field name="tag_id"/><field name="user_ids" widget="many2many_tags"/></group></sheet></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(92, 'helpdesk.team.search', 'helpdesk.team', NULL, 16, 'search', '<search><field name="name"/><filter name="my_teams" string="My Teams" domain="[(''member_ids'', ''in'', uid)]"/><filter name="archived" string="Archived" domain="[(''active'', ''='', False)]"/></search>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(93, 'helpdesk.team.kanban', 'helpdesk.team', NULL, 16, 'kanban', '<kanban highlight_color="color" type="action" action="41"><field name="color"/><tiles><tile string="My open tickets" action="44" domain="[(''user_id'', ''='', uid), (''stage_id.fold'', ''='', False)]" tone="info"/><tile string="Unassigned" action="44" domain="[(''user_id'', ''='', False), (''stage_id.fold'', ''='', False)]" tone="warning"/><tile string="Urgent" action="44" domain="[(''priority'', ''='', ''3''), (''stage_id.fold'', ''='', False)]" tone="warning"/><tile string="Late" action="44" domain="[(''sla_state'', ''='', ''failed''), (''stage_id.fold'', ''='', False)]" tone="danger"/><tile string="Hours to close, 30 days" action="44" domain="[(''close_date'', ''>='', ''today -30d'')]" measure="close_hours:avg" widget="float_time" tone="info"/><tile string="Satisfied, 30 days" action="44" domain="[(''rating'', ''='', ''good'')]" of="[(''rating_date'', ''>='', ''today -30d'')]" tone="success"/></tiles><menu><a type="open">Settings</a><field name="color" widget="kanban_color_picker"/></menu><card><field name="name" class="card-name"/><field name="alias_name" class="muted"/><div class="card-numbers"><span><field name="open_ticket_count"/> open</span><span invisible="not unassigned_tickets"><field name="unassigned_tickets"/> unassigned</span><span invisible="not urgent_ticket"><field name="urgent_ticket"/> urgent</span><span invisible="not sla_failed" class="danger"><field name="sla_failed"/> late</span></div><footer><span><field name="ticket_closed"/> closed in 7 days</span><div class="ms-auto"><field name="member_ids" widget="many2many_avatar_user"/></div></footer></card></kanban>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(94, 'helpdesk.team.list', 'helpdesk.team', NULL, 16, 'list', '<list><field name="sequence"/><field name="name"/><field name="alias_name"/><field name="company_id" groups="base.group_multi_company"/><field name="member_ids" widget="many2many_avatar_user"/><field name="open_ticket_count"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(95, 'helpdesk.team.form', 'helpdesk.team', NULL, 16, 'form', '<form string="Helpdesk Team"><sheet><h1><field name="name" placeholder="Customer Care"/></h1><group><group string="Team"><field name="member_ids" widget="many2many_tags"/><field name="privacy_visibility"/><field name="company_id" groups="base.group_multi_company"/><field name="sequence"/><field name="active"/></group><group string="Emails"><field name="alias_name" placeholder="support@example.com"/></group><group string="Handing out"><field name="auto_assignment"/><field name="assign_method" invisible="not auto_assignment"/></group><group string="Customer Ratings"><field name="use_rating"/></group></group><notebook><page string="Stages" name="stages"><field name="stage_ids" widget="many2many_tags"/></page><page string="Who takes which tag" name="tags" invisible="not auto_assignment or assign_method != ''tags''"><field name="tag_assignment_ids"><list editable="bottom"><field name="tag_id"/><field name="user_ids" widget="many2many_tags"/></list></field></page><page string="Time Promises" name="sla"><group><field name="use_sla"/><field name="resource_calendar_id"/></group><field name="sla_ids" invisible="not use_sla"><list><field name="name"/><field name="priority" widget="priority"/><field name="stage_id"/><field name="time" widget="float_time"/></list></field></page><page string="Silent Tickets" name="silent"><group><field name="auto_close_ticket"/><field name="auto_close_day" invisible="not auto_close_ticket"/><field name="from_stage_ids" widget="many2many_tags" domain="[(''id'', ''in'', stage_ids), (''fold'', ''='', False)]" invisible="not auto_close_ticket"/><field name="to_stage_id" domain="[(''id'', ''in'', stage_ids), (''fold'', ''='', True)]" invisible="not auto_close_ticket"/></group></page><page string="Description" name="description"><field name="description"/></page></notebook></sheet><chatter/></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(96, 'helpdesk.ticket.document', 'helpdesk.ticket', NULL, 16, 'document', '<document string="Ticket" address="partner_id" lang="partner_id.lang"><title string="Ticket"><field name="ticket_ref"/><field name="name"/></title><group><field name="team_id"/><field name="user_id"/><field name="priority"/><field name="stage_id"/><field name="sla_deadline"/></group><field name="description"/></document>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(97, 'res.partner.form.sale', 'res.partner', NULL, 16, NULL, '<data><xpath expr="//group[@name=''contact'']" position="inside"><field name="credit_limit"/><field name="revenue"/></xpath><xpath expr="//sheet" position="inside"><notebook><page string="Orders" name="orders"><field name="order_ids"><list><field name="name"/><field name="state"/><field name="total_amount"/></list></field></page></notebook></xpath></data>', 44, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(98, 'res.partner.list.sale', 'res.partner', NULL, 16, NULL, '<field name="kind" position="after"><field name="credit_limit" groups="sale.group_sale_salesman"/></field>', 46, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(99, 'sale.order.form', 'sale.order', NULL, 16, 'form', '<form string="Sales Order"><header><button name="confirm" string="Confirm" type="object" class="btn-primary" invisible="state != ''draft''"/><field name="state" widget="statusbar"/></header><sheet><group><group name="order"><field name="name" readonly="1"/><field name="partner_id"/><field name="partner_email"/><field name="date_order"/><field name="validity_date"/><field name="company_id" groups="base.group_multi_company"/></group><group name="amounts"><field name="amount"/><field name="total_amount"/><field name="amount_total"/></group></group><notebook><page string="Order Lines" name="lines"><field name="line_ids" readonly="state != ''draft''"><list editable="bottom"><field name="name"/><field name="price"/></list></field><field name="note" nolabel="1" placeholder="Terms and conditions"/></page></notebook></sheet><chatter/></form>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(100, 'sale.order.document', 'sale.order', NULL, 16, 'document', '<document string="Quotation / Order" address="partner_id" lang="partner_id.lang"><title string="Quotation" domain="[(''state'', ''='', ''draft'')]"><field name="name"/></title><title string="Order" domain="[(''state'', ''!='', ''draft'')]"><field name="name"/></title><group><field name="date_order" string="Date" widget="date"/><field name="validity_date" string="Valid until"/><field name="user_id"/></group><field name="line_ids"><list><field name="name" string="Description"/><field name="price" widget="monetary"/></list></field><group class="totals"><field name="total_amount" string="Subtotal" widget="monetary" domain="[(''amount'', ''!='', 0)]"/><field name="amount" widget="monetary" domain="[(''amount'', ''!='', 0)]"/><field name="amount_total" string="Total" widget="monetary"/></group><field name="note"/></document>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(101, 'sale.order.list', 'sale.order', NULL, 16, 'list', '<list><header><button name="confirm" string="Confirm" type="object"/></header><field name="name"/><field name="partner_id"/><field name="state"/><field name="total_amount" sum="Total"/></list>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(102, 'sale.order.search', 'sale.order', NULL, 16, 'search', '<search><field name="name"/><field name="partner_id"/><filter name="draft" string="Draft" domain="[(''state'', ''='', ''draft'')]"/><filter name="confirmed" string="Confirmed" domain="[(''state'', ''='', ''sale'')]"/><filter name="by_customer" string="Customer" context="{''group_by'': ''partner_id''}"/><filter name="by_state" string="Status" context="{''group_by'': ''state''}"/></search>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(103, 'sale.order.graph', 'sale.order', NULL, 16, 'graph', '<graph string="Orders"><field name="partner_id"/><field name="state"/><field name="total_amount" type="measure"/></graph>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(104, 'sale.order.pivot', 'sale.order', NULL, 16, 'pivot', '<pivot string="Orders"><field name="partner_id" type="row"/><field name="state" type="col"/><field name="total_amount" type="measure"/></pivot>', NULL, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(105, 'res.config.settings.form.sale', 'res.config.settings', NULL, 16, NULL, '<xpath expr="//form" position="inside"><app name="sale" string="Sales"><block title="Customers" name="customers_setting_container"><setting id="default_credit"><field name="default_credit"/></setting></block></app></xpath>', 10, NULL, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO loyalty_card VALUES
	(1, 6, 12, 'Ada Example (12)', '2026-12-24 01:42:38.047784', '2026-12-24 01:42:38.047784', 2, 2);
INSERT INTO mail_activity_type VALUES
	(1, 'Call', 'call', 6, 2, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(2, 'Meeting', 'meeting', 9, 0, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(3, 'To-Do', 'todo', 12, 5, true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO mail_provider VALUES
	(1, 'Google', NULL, NULL, '1. Open console.cloud.google.com and make a project.
2. Under "APIs & Services", enable the Gmail API.
3. Under "OAuth consent screen", choose Internal if everybody has an address of your own domain, else External, and add the scope https://mail.google.com/.
4. Under "Credentials", create an OAuth client ID of the kind "Web application", and add the redirect address shown here.
5. Copy the client ID and the client secret into this form.', 'https://accounts.google.com/o/oauth2/v2/auth', 'https://oauth2.googleapis.com/token', 'openid email https://mail.google.com/', 'access_type=offline&prompt=consent', 'smtp.gmail.com', 'ssl', 'imap.gmail.com', NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(2, 'Microsoft', NULL, NULL, '1. Open entra.microsoft.com, App registrations, New registration.
2. Choose who may sign in. For your own organisation only, write its tenant ID instead of "common" in the two addresses below.
3. As the redirect address choose the kind "Web" and give the address shown here.
4. Under "API permissions", add the delegated permissions IMAP.AccessAsUser.All, SMTP.Send, offline_access, openid and email.
5. Under "Certificates & secrets", make a client secret and copy its value at once: it is shown only once.
6. Copy the application (client) ID and that value into this form.
7. In the Exchange admin center, "Authenticated SMTP" has to be on for the mailbox.', 'https://login.microsoftonline.com/common/oauth2/v2.0/authorize', 'https://login.microsoftonline.com/common/oauth2/v2.0/token', 'openid email offline_access https://outlook.office.com/SMTP.Send https://outlook.office.com/IMAP.AccessAsUser.All', 'prompt=select_account', 'smtp.office365.com', 'starttls', 'outlook.office365.com', NULL, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO mail_template VALUES
	(1, 'Ticket: we got your request', 'helpdesk.ticket', '{{name}} (#{{ticket_ref}})', 'Hello,

We got your request and will look into it. Its number is {{ticket_ref}}.

To add something, answer this email.

{{team_id}}', true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(2, 'Ticket: solved', 'helpdesk.ticket', 'Solved: {{name}} (#{{ticket_ref}})', 'Hello,

Your request {{ticket_ref}} is solved. If something is still not right, answer this email.

{{team_id}}', true, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO project_project VALUES
	(1, 'New shop', NULL, true, 10, NULL, NULL, 2, NULL, NULL, 0, 'employees', '2026-12-24 01:42:38.061266', '2026-12-24 01:42:38.061266', 2, 2);
INSERT INTO project_project_follower_rel VALUES
	(1, 2);
INSERT INTO project_task VALUES
	(1, 'Paint the wall', '<p>In <b>green</b></p>', true, 10, '0', 1, NULL, 1, '01_in_progress', NULL, NULL, NULL, NULL, NULL, NULL, 3.5, 0, NULL, '2026-12-24 01:42:38.075601', '2026-12-24 01:42:38.075601', 2, 2),
	(2, 'Buy paint', NULL, true, 10, '0', 1, NULL, NULL, '01_in_progress', NULL, NULL, NULL, NULL, NULL, NULL, 0, 0, 1, '2026-12-24 01:42:38.093123', '2026-12-24 01:42:38.093123', 2, 2);
INSERT INTO project_task_follower_rel VALUES
	(1, 2),
	(2, 2);
INSERT INTO project_task_message VALUES
	(1, 'comment', 'Which green?', 2, NULL, NULL, NULL, NULL, '[]', NULL, NULL, NULL, NULL, 1, '2026-12-24 01:42:51.235747', '2026-12-24 01:42:51.235747', 2, 2);
INSERT INTO project_task_type VALUES
	(1, 'Under way', 1, false, true, '2026-12-24 01:42:38.055018', '2026-12-24 01:42:38.055018', 2, 2);
INSERT INTO res_company VALUES
	(1, 'My Company', true, 10, NULL, 1, 1, NULL, 'light', '#1f4e79', '#6b788c', 'sans', 'local', 210, 297, NULL, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:58.187263', NULL, 1, 1);
INSERT INTO res_company_users_rel VALUES
	(1, 1),
	(1, 2),
	(1, 3),
	(1, 4);
INSERT INTO res_country VALUES
	(1, 'Andorra', 'AD', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(2, 'United Arab Emirates', 'AE', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(3, 'Afghanistan', 'AF', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(4, 'Antigua & Barbuda', 'AG', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(5, 'Anguilla', 'AI', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(6, 'Albania', 'AL', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(7, 'Armenia', 'AM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(8, 'Angola', 'AO', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(9, 'Antarctica', 'AQ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(10, 'Argentina', 'AR', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(11, 'American Samoa', 'AS', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(12, 'Austria', 'AT', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(13, 'Australia', 'AU', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(14, 'Aruba', 'AW', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(15, 'Åland Islands', 'AX', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(16, 'Azerbaijan', 'AZ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(17, 'Bosnia & Herzegovina', 'BA', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(18, 'Barbados', 'BB', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(19, 'Bangladesh', 'BD', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(20, 'Belgium', 'BE', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(21, 'Burkina Faso', 'BF', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(22, 'Bulgaria', 'BG', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(23, 'Bahrain', 'BH', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(24, 'Burundi', 'BI', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(25, 'Benin', 'BJ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(26, 'St. Barthélemy', 'BL', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(27, 'Bermuda', 'BM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(28, 'Brunei', 'BN', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(29, 'Bolivia', 'BO', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(30, 'Bonaire, Sint Eustatius and Saba', 'BQ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(31, 'Brazil', 'BR', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(32, 'Bahamas', 'BS', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(33, 'Bhutan', 'BT', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(34, 'Bouvet Island', 'BV', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(35, 'Botswana', 'BW', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(36, 'Belarus', 'BY', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(37, 'Belize', 'BZ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(38, 'Canada', 'CA', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(39, 'Cocos (Keeling) Islands', 'CC', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(40, 'Congo (DRC)', 'CD', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(41, 'Central African Republic', 'CF', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(42, 'Congo', 'CG', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(43, 'Switzerland', 'CH', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(44, 'Côte d’Ivoire', 'CI', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(45, 'Cook Islands', 'CK', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(46, 'Chile', 'CL', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(47, 'Cameroon', 'CM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(48, 'China', 'CN', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(49, 'Colombia', 'CO', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(50, 'Costa Rica', 'CR', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(51, 'Cuba', 'CU', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(52, 'Cabo Verde', 'CV', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(53, 'Curaçao', 'CW', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(54, 'Christmas Island', 'CX', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(55, 'Cyprus', 'CY', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(56, 'Czechia', 'CZ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(57, 'Germany', 'DE', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(58, 'Djibouti', 'DJ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(59, 'Denmark', 'DK', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(60, 'Dominica', 'DM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(61, 'Dominican Republic', 'DO', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(62, 'Algeria', 'DZ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(63, 'Ecuador', 'EC', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(64, 'Estonia', 'EE', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(65, 'Egypt', 'EG', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(66, 'Western Sahara', 'EH', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(67, 'Eritrea', 'ER', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(68, 'Spain', 'ES', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(69, 'Ethiopia', 'ET', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(70, 'Finland', 'FI', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(71, 'Fiji', 'FJ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(72, 'Falkland Islands', 'FK', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(73, 'Micronesia', 'FM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(74, 'Faroe Islands', 'FO', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(75, 'France', 'FR', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(76, 'Gabon', 'GA', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(77, 'United Kingdom', 'GB', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(78, 'Grenada', 'GD', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(79, 'Georgia', 'GE', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(80, 'French Guiana', 'GF', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(81, 'Guernsey', 'GG', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(82, 'Ghana', 'GH', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(83, 'Gibraltar', 'GI', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(84, 'Greenland', 'GL', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(85, 'Gambia', 'GM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(86, 'Guinea', 'GN', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(87, 'Guadeloupe', 'GP', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(88, 'Equatorial Guinea', 'GQ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(89, 'Greece', 'GR', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(90, 'South Georgia & South Sandwich Islands', 'GS', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(91, 'Guatemala', 'GT', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(92, 'Guam', 'GU', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(93, 'Guinea-Bissau', 'GW', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(94, 'Guyana', 'GY', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(95, 'Hong Kong SAR', 'HK', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(96, 'Heard & McDonald Islands', 'HM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(97, 'Honduras', 'HN', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(98, 'Croatia', 'HR', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(99, 'Haiti', 'HT', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(100, 'Hungary', 'HU', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(101, 'Indonesia', 'ID', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(102, 'Ireland', 'IE', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(103, 'Israel', 'IL', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(104, 'Isle of Man', 'IM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(105, 'India', 'IN', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(106, 'British Indian Ocean Territory', 'IO', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(107, 'Iraq', 'IQ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(108, 'Iran', 'IR', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(109, 'Iceland', 'IS', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(110, 'Italy', 'IT', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(111, 'Jersey', 'JE', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(112, 'Jamaica', 'JM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(113, 'Jordan', 'JO', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(114, 'Japan', 'JP', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(115, 'Kenya', 'KE', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(116, 'Kyrgyzstan', 'KG', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(117, 'Cambodia', 'KH', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(118, 'Kiribati', 'KI', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(119, 'Comoros', 'KM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(120, 'St. Kitts & Nevis', 'KN', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(121, 'North Korea', 'KP', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(122, 'Korea', 'KR', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(123, 'Kuwait', 'KW', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(124, 'Cayman Islands', 'KY', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(125, 'Kazakhstan', 'KZ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(126, 'Laos', 'LA', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(127, 'Lebanon', 'LB', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(128, 'St. Lucia', 'LC', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(129, 'Liechtenstein', 'LI', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(130, 'Sri Lanka', 'LK', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(131, 'Liberia', 'LR', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(132, 'Lesotho', 'LS', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(133, 'Lithuania', 'LT', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(134, 'Luxembourg', 'LU', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(135, 'Latvia', 'LV', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(136, 'Libya', 'LY', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(137, 'Morocco', 'MA', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(138, 'Monaco', 'MC', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(139, 'Moldova', 'MD', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(140, 'Montenegro', 'ME', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(141, 'St. Martin', 'MF', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(142, 'Madagascar', 'MG', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(143, 'Marshall Islands', 'MH', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(144, 'North Macedonia', 'MK', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(145, 'Mali', 'ML', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(146, 'Myanmar', 'MM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(147, 'Mongolia', 'MN', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(148, 'Macao SAR', 'MO', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(149, 'Northern Mariana Islands', 'MP', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(150, 'Martinique', 'MQ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(151, 'Mauritania', 'MR', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(152, 'Montserrat', 'MS', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(153, 'Malta', 'MT', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(154, 'Mauritius', 'MU', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(155, 'Maldives', 'MV', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(156, 'Malawi', 'MW', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(157, 'Mexico', 'MX', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(158, 'Malaysia', 'MY', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(159, 'Mozambique', 'MZ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(160, 'Namibia', 'NA', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(161, 'New Caledonia', 'NC', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(162, 'Niger', 'NE', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(163, 'Norfolk Island', 'NF', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(164, 'Nigeria', 'NG', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(165, 'Nicaragua', 'NI', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(166, 'Netherlands', 'NL', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(167, 'Norway', 'NO', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(168, 'Nepal', 'NP', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(169, 'Nauru', 'NR', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(170, 'Niue', 'NU', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(171, 'New Zealand', 'NZ', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(172, 'Oman', 'OM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(173, 'Panama', 'PA', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(174, 'Peru', 'PE', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(175, 'French Polynesia', 'PF', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(176, 'Papua New Guinea', 'PG', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(177, 'Philippines', 'PH', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(178, 'Pakistan', 'PK', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(179, 'Poland', 'PL', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(180, 'St. Pierre & Miquelon', 'PM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(181, 'Pitcairn Islands', 'PN', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(182, 'Puerto Rico', 'PR', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(183, 'Palestinian Authority', 'PS', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(184, 'Portugal', 'PT', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(185, 'Palau', 'PW', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(186, 'Paraguay', 'PY', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(187, 'Qatar', 'QA', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(188, 'Réunion', 'RE', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(189, 'Romania', 'RO', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(190, 'Serbia', 'RS', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(191, 'Russia', 'RU', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(192, 'Rwanda', 'RW', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(193, 'Saudi Arabia', 'SA', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(194, 'Solomon Islands', 'SB', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(195, 'Seychelles', 'SC', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(196, 'Sudan', 'SD', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(197, 'Sweden', 'SE', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(198, 'Singapore', 'SG', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(199, 'St Helena, Ascension, Tristan da Cunha', 'SH', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(200, 'Slovenia', 'SI', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(201, 'Svalbard & Jan Mayen', 'SJ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(202, 'Slovakia', 'SK', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(203, 'Sierra Leone', 'SL', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(204, 'San Marino', 'SM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(205, 'Senegal', 'SN', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(206, 'Somalia', 'SO', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(207, 'Suriname', 'SR', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(208, 'South Sudan', 'SS', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(209, 'São Tomé & Príncipe', 'ST', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(210, 'El Salvador', 'SV', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(211, 'Sint Maarten', 'SX', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(212, 'Syria', 'SY', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(213, 'Eswatini', 'SZ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(214, 'Turks & Caicos Islands', 'TC', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(215, 'Chad', 'TD', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(216, 'French Southern Territories', 'TF', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(217, 'Togo', 'TG', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(218, 'Thailand', 'TH', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(219, 'Tajikistan', 'TJ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(220, 'Tokelau', 'TK', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(221, 'Timor-Leste', 'TL', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(222, 'Turkmenistan', 'TM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(223, 'Tunisia', 'TN', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(224, 'Tonga', 'TO', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(225, 'Turkey', 'TR', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(226, 'Trinidad & Tobago', 'TT', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(227, 'Tuvalu', 'TV', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(228, 'Taiwan', 'TW', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(229, 'Tanzania', 'TZ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(230, 'Ukraine', 'UA', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(231, 'Uganda', 'UG', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(232, 'U.S. Outlying Islands', 'UM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(233, 'United States', 'US', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(234, 'Uruguay', 'UY', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(235, 'Uzbekistan', 'UZ', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(236, 'Vatican City', 'VA', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(237, 'St. Vincent & Grenadines', 'VC', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(238, 'Venezuela', 'VE', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(239, 'British Virgin Islands', 'VG', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(240, 'U.S. Virgin Islands', 'VI', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(241, 'Vietnam', 'VN', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(242, 'Vanuatu', 'VU', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(243, 'Wallis & Futuna', 'WF', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(244, 'Samoa', 'WS', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(245, 'Yemen', 'YE', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(246, 'Mayotte', 'YT', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(247, 'South Africa', 'ZA', 'after', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(248, 'Zambia', 'ZM', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(249, 'Zimbabwe', 'ZW', 'before', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL);
INSERT INTO res_country_state VALUES
	(1, 233, 'Alabama', 'AL', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(2, 233, 'Alaska', 'AK', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(3, 233, 'Arizona', 'AZ', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(4, 233, 'Arkansas', 'AR', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(5, 233, 'California', 'CA', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(6, 233, 'Colorado', 'CO', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(7, 233, 'Connecticut', 'CT', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(8, 233, 'Delaware', 'DE', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(9, 233, 'District of Columbia', 'DC', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(10, 233, 'Florida', 'FL', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(11, 233, 'Georgia', 'GA', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(12, 233, 'Hawaii', 'HI', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(13, 233, 'Idaho', 'ID', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(14, 233, 'Illinois', 'IL', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(15, 233, 'Indiana', 'IN', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(16, 233, 'Iowa', 'IA', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(17, 233, 'Kansas', 'KS', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(18, 233, 'Kentucky', 'KY', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(19, 233, 'Louisiana', 'LA', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(20, 233, 'Maine', 'ME', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(21, 233, 'Maryland', 'MD', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(22, 233, 'Massachusetts', 'MA', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(23, 233, 'Michigan', 'MI', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(24, 233, 'Minnesota', 'MN', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(25, 233, 'Mississippi', 'MS', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(26, 233, 'Missouri', 'MO', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(27, 233, 'Montana', 'MT', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(28, 233, 'Nebraska', 'NE', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(29, 233, 'Nevada', 'NV', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(30, 233, 'New Hampshire', 'NH', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(31, 233, 'New Jersey', 'NJ', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(32, 233, 'New Mexico', 'NM', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(33, 233, 'New York', 'NY', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(34, 233, 'North Carolina', 'NC', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(35, 233, 'North Dakota', 'ND', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(36, 233, 'Ohio', 'OH', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(37, 233, 'Oklahoma', 'OK', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(38, 233, 'Oregon', 'OR', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(39, 233, 'Pennsylvania', 'PA', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(40, 233, 'Rhode Island', 'RI', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(41, 233, 'South Carolina', 'SC', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(42, 233, 'South Dakota', 'SD', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(43, 233, 'Tennessee', 'TN', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(44, 233, 'Texas', 'TX', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(45, 233, 'Utah', 'UT', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(46, 233, 'Vermont', 'VT', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(47, 233, 'Virginia', 'VA', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(48, 233, 'Washington', 'WA', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(49, 233, 'West Virginia', 'WV', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(50, 233, 'Wisconsin', 'WI', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(51, 233, 'Wyoming', 'WY', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(52, 38, 'Alberta', 'AB', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(53, 38, 'British Columbia', 'BC', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(54, 38, 'Manitoba', 'MB', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(55, 38, 'New Brunswick', 'NB', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(56, 38, 'Newfoundland and Labrador', 'NL', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(57, 38, 'Nova Scotia', 'NS', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(58, 38, 'Northwest Territories', 'NT', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(59, 38, 'Nunavut', 'NU', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(60, 38, 'Ontario', 'ON', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(61, 38, 'Prince Edward Island', 'PE', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(62, 38, 'Quebec', 'QC', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(63, 38, 'Saskatchewan', 'SK', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(64, 38, 'Yukon', 'YT', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL);
INSERT INTO res_currency VALUES
	(1, 'USD', 'United States dollar', '$', 0.01, 2, true, 'before', 'Dollars', 'Cents', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(2, 'EUR', 'Euro', '€', 0.01, 2, true, 'after', 'Euros', 'Cents', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(3, 'GBP', 'Pound sterling', '£', 0.01, 2, false, 'before', 'Pounds', 'Pence', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(4, 'JPY', 'Japanese yen', '¥', 1, 0, false, 'before', 'Yen', 'Sen', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(5, 'CHF', 'Swiss franc', 'CHF', 0.01, 2, false, 'after', 'Francs', 'Centimes', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(6, 'CAD', 'Canadian dollar', '$', 0.01, 2, false, 'before', 'Dollars', 'Cents', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(7, 'AUD', 'Australian dollar', '$', 0.01, 2, false, 'before', 'Dollars', 'Cents', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(8, 'NZD', 'New Zealand dollar', '$', 0.01, 2, false, 'before', 'Dollars', 'Cents', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(9, 'CNY', 'Chinese yuan', '¥', 0.01, 2, false, 'before', 'Yuan', 'Fen', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(10, 'HKD', 'Hong Kong dollar', '$', 0.01, 2, false, 'before', 'Dollars', 'Cents', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(11, 'SGD', 'Singapore dollar', 'S$', 0.01, 2, false, 'before', 'Dollars', 'Cents', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(12, 'INR', 'Indian rupee', '₹', 0.01, 2, false, 'before', 'Rupees', 'Paise', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(13, 'MXN', 'Mexican peso', '$', 0.01, 2, false, 'before', 'Pesos', 'Centavos', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(14, 'BRL', 'Brazilian real', 'R$', 0.01, 2, false, 'before', 'Reais', 'Centavos', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(15, 'ZAR', 'South African rand', 'R', 0.01, 2, false, 'before', 'Rand', 'Cents', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(16, 'SEK', 'Swedish krona', 'kr', 0.01, 2, false, 'after', 'Kronor', 'Öre', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(17, 'NOK', 'Norwegian krone', 'kr', 0.01, 2, false, 'after', 'Kroner', 'Øre', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(18, 'DKK', 'Danish krone', 'kr', 0.01, 2, false, 'after', 'Kroner', 'Øre', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(19, 'PLN', 'Polish złoty', 'zł', 0.01, 2, false, 'after', 'Zlotys', 'Groszy', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(20, 'AED', 'United Arab Emirates dirham', 'د.إ', 0.01, 2, false, 'after', 'Dirhams', 'Fils', '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL);
INSERT INTO res_groups VALUES
	(2, 'Contact Creation', 'Contact Creation', 'Makes, changes and deletes contacts.', false, NULL, 0, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(4, 'Access to export feature', 'Export / Access to export feature', 'Takes records out as Excel or CSV files: those they may read anyway.', false, NULL, 0, 2, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(5, 'Access to import feature', 'Import / Access to import feature', 'Adds and changes records from Excel or CSV files: those they may create or change anyway.', false, NULL, 0, 3, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(6, 'Public', 'Public', 'Visitors who are not logged in, as the public user: they read only what an app publishes, and change nothing.', false, NULL, 0, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(3, 'Access Rights', 'Administration / Access Rights', 'Manages users, the roles they hold and the companies they work in.', false, 10, 0, 1, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(11, 'User', 'Helpdesk / User', 'Works on the tickets of the teams open to every Help Desk user, and of those they are a member of.', false, 10, 0, 11, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(12, 'Administrator', 'Helpdesk / Administrator', 'Makes teams, their stages and promises, and sees all of them.', false, 20, 0, 11, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(7, 'Settings', 'Administration / Settings', 'Administers the database: roles, what they may do, and every setting.', false, 20, 0, 1, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(8, 'Sorts incoming emails', 'Email / Sorts incoming emails', 'Reads the emails that fit nowhere and puts them where they belong.', false, 10, 0, 9, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(1, 'Internal User', 'Internal User', 'Someone who works in the database: the role most others are built on.', false, NULL, 0, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:58.187263', NULL, 1),
	(9, 'User', 'Project / User', 'Works on the tasks of the projects open to every project user, and of those they are invited to.', false, 10, 0, 10, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(10, 'Administrator', 'Project / Administrator', 'Makes projects, says who sees them, and sees all of them.', false, 20, 0, 10, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(15, 'Administrator', 'Sales / Administrator', 'May also delete orders.', false, 30, 0, 12, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(13, 'User: Own Documents Only', 'Sales / User: Own Documents Only', 'Makes and changes orders, and sees those where they are the salesperson or nobody is.', false, 10, 0, 12, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(14, 'User: All Documents', 'Sales / User: All Documents', 'Sees every order of the companies they work in.', false, 20, 0, 12, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(16, 'User: Own Cards', 'Loyalty / User: Own Cards', 'Hands out cards and sees the ones they handed out.', false, 10, 0, 13, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(17, 'Administrator', 'Loyalty / Administrator', 'Sees and changes every card.', false, 20, 0, 13, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO res_groups_implied_rel VALUES
	(2, 1),
	(3, 1),
	(3, 2),
	(7, 3),
	(7, 5),
	(8, 1),
	(9, 1),
	(10, 9),
	(11, 1),
	(12, 11),
	(13, 1),
	(14, 13),
	(15, 14),
	(16, 1),
	(17, 16);
INSERT INTO res_groups_privilege VALUES
	(1, 'Administration', NULL, 900, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(2, 'Export', NULL, 80, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(3, 'Import', NULL, 81, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(9, 'Email', NULL, 50, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(10, 'Project', NULL, 25, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(11, 'Helpdesk', NULL, 26, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(12, 'Sales', NULL, 20, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(13, 'Loyalty', NULL, 30, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO res_groups_users_rel VALUES
	(2, 7),
	(2, 2),
	(2, 4),
	(3, 6),
	(2, 10),
	(2, 12),
	(2, 15),
	(2, 17);
INSERT INTO res_partner VALUES
	(1, 'My Company', 'contact', NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, true, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL, 'person', 100),
	(2, 'System', 'contact', NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, false, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL, 'person', 100),
	(3, 'Administrator', 'contact', NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, true, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', 1, 1, 'person', 100),
	(4, 'Public user', 'contact', NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, false, NULL, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', 1, 1, 'person', 100),
	(5, 'Example House', 'contact', NULL, NULL, NULL, NULL, NULL, 'Ghent', NULL, NULL, NULL, NULL, NULL, true, NULL, '2026-12-24 01:42:37.834908', '2026-12-24 01:42:37.834908', 2, 2, 'company', 100),
	(6, 'Ada Example', 'contact', 'ada@house.example', NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, true, 5, '2026-12-24 01:42:38.020925', '2026-12-24 01:42:38.020925', 2, 2, 'person', 100),
	(7, 'Sal Example', 'contact', 'sal@house.example', NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, true, NULL, '2026-12-24 01:42:38.294549', '2026-12-24 01:42:38.294549', 2, 2, 'person', 100);
INSERT INTO res_partner_follower_rel VALUES
	(5, 2),
	(6, 2),
	(7, 2);
INSERT INTO res_partner_res_partner_tag_rel VALUES
	(5, 1),
	(5, 2),
	(6, 1);
INSERT INTO res_partner_tag VALUES
	(1, 'Customer', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(2, 'Supplier', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO res_users VALUES
	(1, 2, '__system__', NULL, false, 1, false, false, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', NULL, NULL),
	(3, 4, '__public__', NULL, false, 1, true, true, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:51.854561', 1, 1),
	(2, 3, 'admin', NULL, true, 1, false, false, false, '2026-12-24 01:41:51.854561', '2026-12-24 01:41:53.441144', 1, 1),
	(4, 7, 'sal', NULL, true, 1, false, false, false, '2026-12-24 01:42:38.294549', '2026-12-24 01:42:38.294549', 2, 2);
INSERT INTO resource_calendar VALUES
	(1, 'Standard 40 hours/week', true, NULL, 'America/Chicago', '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO resource_calendar_attendance VALUES
	(1, 1, '0', 8, 12, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(2, 1, '0', 13, 17, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(3, 1, '1', 8, 12, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(4, 1, '1', 13, 17, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(5, 1, '2', 8, 12, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(6, 1, '2', 13, 17, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(7, 1, '3', 8, 12, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(8, 1, '3', 13, 17, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(9, 1, '4', 8, 12, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1),
	(10, 1, '4', 13, 17, '2026-12-24 01:41:58.187263', '2026-12-24 01:41:58.187263', 1, 1);
INSERT INTO rule_group_rel VALUES
	(1, 3),
	(3, 4),
	(1, 5),
	(3, 6),
	(1, 8),
	(7, 9),
	(1, 11),
	(7, 12),
	(1, 13),
	(7, 14),
	(1, 16),
	(7, 17),
	(1, 18),
	(7, 19),
	(1, 27),
	(9, 30),
	(10, 31),
	(9, 33),
	(10, 34),
	(11, 39),
	(12, 40),
	(11, 42),
	(12, 43),
	(11, 45),
	(12, 46),
	(11, 48),
	(12, 49),
	(11, 51),
	(12, 52),
	(13, 54),
	(14, 55),
	(13, 57),
	(14, 58),
	(16, 60),
	(17, 61);
INSERT INTO sale_order VALUES
	(1, 'S00002', 5, '2026-12-02 10:00:00', NULL, NULL, 0, 'draft', 0, 2, 1, '2026-12-24 01:42:38.03655', '2026-12-24 01:42:38.03655', 2, 2),
	(2, 'S00001', 6, '2026-12-01 09:30:00', NULL, 'By the back door', 0, 'draft', 249.5, 2, 1, '2026-12-24 01:42:51.175475', '2026-12-24 01:42:51.175475', 2, 2);
INSERT INTO sale_order_follower_rel VALUES
	(1, 2),
	(2, 2);
INSERT INTO sale_order_line VALUES
	(1, 'Chair', 2, 49.5, '2026-12-24 01:42:51.18591', '2026-12-24 01:42:51.18591', 2, 2),
	(2, 'Table', 2, 200, '2026-12-24 01:42:51.205506', '2026-12-24 01:42:51.205506', 2, 2);
INSERT INTO sale_order_message VALUES
	(1, 'change', NULL, 2, NULL, NULL, NULL, NULL, NULL, NULL, NULL, 'total_amount', '[{"new": 49.5, "old": 0.0, "field": "total_amount"}]', 2, '2026-12-24 01:42:51.18591', '2026-12-24 01:42:51.18591', 2, 2),
	(9, 'change', NULL, 2, NULL, NULL, NULL, NULL, NULL, NULL, NULL, 'total_amount', '[{"new": 249.5, "old": 49.5, "field": "total_amount"}]', 2, '2026-12-24 01:42:51.205506', '2026-12-24 01:42:51.205506', 2, 2);
INSERT INTO strata_app VALUES
	('base'),
	('contacts'),
	('helpdesk'),
	('loyalty'),
	('mail'),
	('project'),
	('resource'),
	('sale');
INSERT INTO strata_change VALUES
	(2139);
SELECT pg_catalog.setval('helpdesk_stage_id_seq', 8, true);
SELECT pg_catalog.setval('helpdesk_team_id_seq', 1, true);
SELECT pg_catalog.setval('helpdesk_ticket_id_seq', 1, true);
SELECT pg_catalog.setval('ir_act_window_id_seq', 80, true);
SELECT pg_catalog.setval('ir_config_parameter_id_seq', 2, true);
SELECT pg_catalog.setval('ir_cron_id_seq', 6, true);
SELECT pg_catalog.setval('ir_filters_id_seq', 1, true);
SELECT pg_catalog.setval('ir_model_access_id_seq', 98, true);
SELECT pg_catalog.setval('ir_model_data_id_seq', 1029, true);
SELECT pg_catalog.setval('ir_model_id_seq', 104, true);
SELECT pg_catalog.setval('ir_module_module_id_seq', 10, true);
SELECT pg_catalog.setval('ir_rule_id_seq', 80, true);
SELECT pg_catalog.setval('ir_sequence_id_seq', 2, true);
SELECT pg_catalog.setval('ir_setting_id_seq', 31, true);
SELECT pg_catalog.setval('ir_ui_menu_id_seq', 80, true);
SELECT pg_catalog.setval('ir_ui_view_id_seq', 144, true);
SELECT pg_catalog.setval('loyalty_card_id_seq', 1, true);
SELECT pg_catalog.setval('mail_activity_type_id_seq', 8, true);
SELECT pg_catalog.setval('mail_provider_id_seq', 8, true);
SELECT pg_catalog.setval('mail_template_id_seq', 8, true);
SELECT pg_catalog.setval('project_project_id_seq', 1, true);
SELECT pg_catalog.setval('project_task_id_seq', 2, true);
SELECT pg_catalog.setval('project_task_message_id_seq', 1, true);
SELECT pg_catalog.setval('project_task_type_id_seq', 8, true);
SELECT pg_catalog.setval('res_company_id_seq', 1, true);
SELECT pg_catalog.setval('res_country_id_seq', 504, true);
SELECT pg_catalog.setval('res_country_state_id_seq', 120, true);
SELECT pg_catalog.setval('res_currency_id_seq', 20, true);
SELECT pg_catalog.setval('res_groups_id_seq', 17, true);
SELECT pg_catalog.setval('res_groups_privilege_id_seq', 16, true);
SELECT pg_catalog.setval('res_partner_id_seq', 7, true);
SELECT pg_catalog.setval('res_partner_tag_id_seq', 8, true);
SELECT pg_catalog.setval('res_users_history_id_seq', 1, true);
SELECT pg_catalog.setval('res_users_id_seq', 4, true);
SELECT pg_catalog.setval('res_users_session_id_seq', 6, true);
SELECT pg_catalog.setval('resource_calendar_attendance_id_seq', 10, true);
SELECT pg_catalog.setval('resource_calendar_id_seq', 8, true);
SELECT pg_catalog.setval('sale_order_id_seq', 2, true);
SELECT pg_catalog.setval('sale_order_line_id_seq', 2, true);
SELECT pg_catalog.setval('sale_order_message_id_seq', 16, true);
SELECT pg_catalog.setval('strata_counter_fd7c3e7541e8f1f6_1', 0, true);
ALTER TABLE ONLY fetchmail_server
    ADD CONSTRAINT fetchmail_server_pkey PRIMARY KEY (id);
ALTER TABLE ONLY helpdesk_sla_exclude_stage_rel
    ADD CONSTRAINT helpdesk_sla_exclude_stage_rel_pkey PRIMARY KEY (sla_id, stage_id);
ALTER TABLE ONLY helpdesk_sla_helpdesk_tag_rel
    ADD CONSTRAINT helpdesk_sla_helpdesk_tag_rel_pkey PRIMARY KEY (helpdesk_sla_id, helpdesk_tag_id);
ALTER TABLE ONLY helpdesk_sla
    ADD CONSTRAINT helpdesk_sla_pkey PRIMARY KEY (id);
ALTER TABLE ONLY helpdesk_sla_res_partner_rel
    ADD CONSTRAINT helpdesk_sla_res_partner_rel_pkey PRIMARY KEY (helpdesk_sla_id, res_partner_id);
ALTER TABLE ONLY helpdesk_sla_status
    ADD CONSTRAINT helpdesk_sla_status_pkey PRIMARY KEY (id);
ALTER TABLE ONLY helpdesk_sla_status
    ADD CONSTRAINT helpdesk_sla_status_ticket_sla_unique UNIQUE (ticket_id, sla_id);
COMMENT ON CONSTRAINT helpdesk_sla_status_ticket_sla_unique ON helpdesk_sla_status IS 'strata: UNIQUE ("ticket_id", "sla_id")';
ALTER TABLE ONLY helpdesk_stage_helpdesk_team_rel
    ADD CONSTRAINT helpdesk_stage_helpdesk_team_rel_pkey PRIMARY KEY (helpdesk_stage_id, helpdesk_team_id);
ALTER TABLE ONLY helpdesk_stage
    ADD CONSTRAINT helpdesk_stage_pkey PRIMARY KEY (id);
ALTER TABLE ONLY helpdesk_tag_assignment
    ADD CONSTRAINT helpdesk_tag_assignment_pkey PRIMARY KEY (id);
ALTER TABLE ONLY helpdesk_tag_assignment_res_users_rel
    ADD CONSTRAINT helpdesk_tag_assignment_res_users_rel_pkey PRIMARY KEY (helpdesk_tag_assignment_id, res_users_id);
ALTER TABLE ONLY helpdesk_tag_assignment
    ADD CONSTRAINT helpdesk_tag_assignment_tag_team_unique UNIQUE (team_id, tag_id);
COMMENT ON CONSTRAINT helpdesk_tag_assignment_tag_team_unique ON helpdesk_tag_assignment IS 'strata: UNIQUE ("team_id", "tag_id")';
ALTER TABLE ONLY helpdesk_tag_helpdesk_ticket_rel
    ADD CONSTRAINT helpdesk_tag_helpdesk_ticket_rel_pkey PRIMARY KEY (helpdesk_ticket_id, helpdesk_tag_id);
ALTER TABLE ONLY helpdesk_tag
    ADD CONSTRAINT helpdesk_tag_pkey PRIMARY KEY (id);
ALTER TABLE ONLY helpdesk_team_attachment_ids_rel
    ADD CONSTRAINT helpdesk_team_attachment_ids_rel_pkey PRIMARY KEY (helpdesk_team_id, ir_attachment_id);
ALTER TABLE ONLY helpdesk_team_follower_rel
    ADD CONSTRAINT helpdesk_team_follower_rel_pkey PRIMARY KEY (res_id, user_id);
ALTER TABLE ONLY helpdesk_team_from_stage_rel
    ADD CONSTRAINT helpdesk_team_from_stage_rel_pkey PRIMARY KEY (team_id, stage_id);
ALTER TABLE ONLY helpdesk_team_message_attachment_ids_rel
    ADD CONSTRAINT helpdesk_team_message_attachment_ids_rel_pkey PRIMARY KEY (helpdesk_team_message_id, ir_attachment_id);
ALTER TABLE ONLY helpdesk_team_message
    ADD CONSTRAINT helpdesk_team_message_pkey PRIMARY KEY (id);
ALTER TABLE ONLY helpdesk_team
    ADD CONSTRAINT helpdesk_team_pkey PRIMARY KEY (id);
ALTER TABLE ONLY helpdesk_team_res_users_rel
    ADD CONSTRAINT helpdesk_team_res_users_rel_pkey PRIMARY KEY (helpdesk_team_id, res_users_id);
ALTER TABLE ONLY helpdesk_ticket_activity
    ADD CONSTRAINT helpdesk_ticket_activity_pkey PRIMARY KEY (id);
ALTER TABLE ONLY helpdesk_ticket_attachment_ids_rel
    ADD CONSTRAINT helpdesk_ticket_attachment_ids_rel_pkey PRIMARY KEY (helpdesk_ticket_id, ir_attachment_id);
ALTER TABLE ONLY helpdesk_ticket_follower_rel
    ADD CONSTRAINT helpdesk_ticket_follower_rel_pkey PRIMARY KEY (res_id, user_id);
ALTER TABLE ONLY helpdesk_ticket_message_attachment_ids_rel
    ADD CONSTRAINT helpdesk_ticket_message_attachment_ids_rel_pkey PRIMARY KEY (helpdesk_ticket_message_id, ir_attachment_id);
ALTER TABLE ONLY helpdesk_ticket_message
    ADD CONSTRAINT helpdesk_ticket_message_pkey PRIMARY KEY (id);
ALTER TABLE ONLY helpdesk_ticket
    ADD CONSTRAINT helpdesk_ticket_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_acme_account
    ADD CONSTRAINT ir_acme_account_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_acme_challenge
    ADD CONSTRAINT ir_acme_challenge_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_act_client
    ADD CONSTRAINT ir_act_client_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_act_server_group_rel
    ADD CONSTRAINT ir_act_server_group_rel_pkey PRIMARY KEY (act_id, gid);
ALTER TABLE ONLY ir_act_server
    ADD CONSTRAINT ir_act_server_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_act_url
    ADD CONSTRAINT ir_act_url_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_act_window
    ADD CONSTRAINT ir_act_window_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_attachment_going
    ADD CONSTRAINT ir_attachment_going_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_attachment
    ADD CONSTRAINT ir_attachment_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_certificate
    ADD CONSTRAINT ir_certificate_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_config_parameter
    ADD CONSTRAINT ir_config_parameter_key_uniq UNIQUE (key);
COMMENT ON CONSTRAINT ir_config_parameter_key_uniq ON ir_config_parameter IS 'strata: UNIQUE ("key")';
ALTER TABLE ONLY ir_config_parameter
    ADD CONSTRAINT ir_config_parameter_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_cron
    ADD CONSTRAINT ir_cron_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_cron_trigger
    ADD CONSTRAINT ir_cron_trigger_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_deletion
    ADD CONSTRAINT ir_deletion_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_deletion_record
    ADD CONSTRAINT ir_deletion_record_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_filters
    ADD CONSTRAINT ir_filters_name_model_uid_unique UNIQUE (model_id, user_id, name);
COMMENT ON CONSTRAINT ir_filters_name_model_uid_unique ON ir_filters IS 'strata: UNIQUE ("model_id", "user_id", "name")';
ALTER TABLE ONLY ir_filters
    ADD CONSTRAINT ir_filters_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_filters_res_users_rel
    ADD CONSTRAINT ir_filters_res_users_rel_pkey PRIMARY KEY (filter_id, user_id);
ALTER TABLE ONLY ir_job_activity
    ADD CONSTRAINT ir_job_activity_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_job
    ADD CONSTRAINT ir_job_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_mail_server
    ADD CONSTRAINT ir_mail_server_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_model_access
    ADD CONSTRAINT ir_model_access_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_model_data
    ADD CONSTRAINT ir_model_data_module_name_uniq UNIQUE (module, name);
COMMENT ON CONSTRAINT ir_model_data_module_name_uniq ON ir_model_data IS 'strata: UNIQUE ("module", "name")';
ALTER TABLE ONLY ir_model_data
    ADD CONSTRAINT ir_model_data_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_model
    ADD CONSTRAINT ir_model_obj_name_uniq UNIQUE (model);
COMMENT ON CONSTRAINT ir_model_obj_name_uniq ON ir_model IS 'strata: UNIQUE ("model")';
ALTER TABLE ONLY ir_model
    ADD CONSTRAINT ir_model_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_module_module
    ADD CONSTRAINT ir_module_module_name_uniq UNIQUE (name);
COMMENT ON CONSTRAINT ir_module_module_name_uniq ON ir_module_module IS 'strata: UNIQUE ("name")';
ALTER TABLE ONLY ir_module_module
    ADD CONSTRAINT ir_module_module_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_notice_attachment_ids_rel
    ADD CONSTRAINT ir_notice_attachment_ids_rel_pkey PRIMARY KEY (ir_notice_id, ir_attachment_id);
ALTER TABLE ONLY ir_notice_follower_rel
    ADD CONSTRAINT ir_notice_follower_rel_pkey PRIMARY KEY (res_id, user_id);
ALTER TABLE ONLY ir_notice_message_attachment_ids_rel
    ADD CONSTRAINT ir_notice_message_attachment_ids_rel_pkey PRIMARY KEY (ir_notice_message_id, ir_attachment_id);
ALTER TABLE ONLY ir_notice_message
    ADD CONSTRAINT ir_notice_message_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_notice
    ADD CONSTRAINT ir_notice_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_open_link
    ADD CONSTRAINT ir_open_link_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_printer_job
    ADD CONSTRAINT ir_printer_job_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_printer
    ADD CONSTRAINT ir_printer_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_printer_res_users_rel
    ADD CONSTRAINT ir_printer_res_users_rel_pkey PRIMARY KEY (printer_id, user_id);
ALTER TABLE ONLY ir_rule
    ADD CONSTRAINT ir_rule_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_sequence
    ADD CONSTRAINT ir_sequence_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_setting
    ADD CONSTRAINT ir_setting_key_scope_uniq UNIQUE (key, scope);
COMMENT ON CONSTRAINT ir_setting_key_scope_uniq ON ir_setting IS 'strata: UNIQUE ("key", "scope")';
ALTER TABLE ONLY ir_setting
    ADD CONSTRAINT ir_setting_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_ui_menu_group_rel
    ADD CONSTRAINT ir_ui_menu_group_rel_pkey PRIMARY KEY (menu_id, gid);
ALTER TABLE ONLY ir_ui_menu
    ADD CONSTRAINT ir_ui_menu_pkey PRIMARY KEY (id);
ALTER TABLE ONLY ir_ui_view
    ADD CONSTRAINT ir_ui_view_pkey PRIMARY KEY (id);
ALTER TABLE ONLY loyalty_card
    ADD CONSTRAINT loyalty_card_pkey PRIMARY KEY (id);
ALTER TABLE ONLY mail_activity_type
    ADD CONSTRAINT mail_activity_type_pkey PRIMARY KEY (id);
ALTER TABLE ONLY mail_alias
    ADD CONSTRAINT mail_alias_alias_unique UNIQUE (alias_name);
COMMENT ON CONSTRAINT mail_alias_alias_unique ON mail_alias IS 'strata: UNIQUE ("alias_name")';
ALTER TABLE ONLY mail_alias
    ADD CONSTRAINT mail_alias_pkey PRIMARY KEY (id);
ALTER TABLE ONLY mail_mail
    ADD CONSTRAINT mail_mail_pkey PRIMARY KEY (id);
ALTER TABLE ONLY mail_mailbox
    ADD CONSTRAINT mail_mailbox_mailbox_user UNIQUE (user_id);
COMMENT ON CONSTRAINT mail_mailbox_mailbox_user ON mail_mailbox IS 'strata: UNIQUE ("user_id")';
ALTER TABLE ONLY mail_mailbox
    ADD CONSTRAINT mail_mailbox_pkey PRIMARY KEY (id);
ALTER TABLE ONLY mail_notification
    ADD CONSTRAINT mail_notification_pkey PRIMARY KEY (id);
ALTER TABLE ONLY mail_permission
    ADD CONSTRAINT mail_permission_pkey PRIMARY KEY (id);
ALTER TABLE ONLY mail_provider
    ADD CONSTRAINT mail_provider_pkey PRIMARY KEY (id);
ALTER TABLE ONLY mail_received_attachment_ids_rel
    ADD CONSTRAINT mail_received_attachment_ids_rel_pkey PRIMARY KEY (mail_received_id, ir_attachment_id);
ALTER TABLE ONLY mail_received
    ADD CONSTRAINT mail_received_pkey PRIMARY KEY (id);
ALTER TABLE ONLY mail_template_other
    ADD CONSTRAINT mail_template_other_pkey PRIMARY KEY (id);
ALTER TABLE ONLY mail_template_other
    ADD CONSTRAINT mail_template_other_template_lang_unique UNIQUE (template_id, lang);
COMMENT ON CONSTRAINT mail_template_other_template_lang_unique ON mail_template_other IS 'strata: UNIQUE ("template_id", "lang")';
ALTER TABLE ONLY mail_template
    ADD CONSTRAINT mail_template_pkey PRIMARY KEY (id);
ALTER TABLE ONLY project_project_activity
    ADD CONSTRAINT project_project_activity_pkey PRIMARY KEY (id);
ALTER TABLE ONLY project_project_attachment_ids_rel
    ADD CONSTRAINT project_project_attachment_ids_rel_pkey PRIMARY KEY (project_project_id, ir_attachment_id);
ALTER TABLE ONLY project_project_follower_rel
    ADD CONSTRAINT project_project_follower_rel_pkey PRIMARY KEY (res_id, user_id);
ALTER TABLE ONLY project_project_message_attachment_ids_rel
    ADD CONSTRAINT project_project_message_attachment_ids_rel_pkey PRIMARY KEY (project_project_message_id, ir_attachment_id);
ALTER TABLE ONLY project_project_message
    ADD CONSTRAINT project_project_message_pkey PRIMARY KEY (id);
ALTER TABLE ONLY project_project
    ADD CONSTRAINT project_project_pkey PRIMARY KEY (id);
ALTER TABLE ONLY project_project_project_tags_rel
    ADD CONSTRAINT project_project_project_tags_rel_pkey PRIMARY KEY (project_project_id, project_tags_id);
ALTER TABLE ONLY project_project_project_task_type_rel
    ADD CONSTRAINT project_project_project_task_type_rel_pkey PRIMARY KEY (project_task_type_id, project_project_id);
ALTER TABLE ONLY project_project_res_users_rel
    ADD CONSTRAINT project_project_res_users_rel_pkey PRIMARY KEY (project_project_id, res_users_id);
ALTER TABLE ONLY project_tags
    ADD CONSTRAINT project_tags_pkey PRIMARY KEY (id);
ALTER TABLE ONLY project_tags_project_task_rel
    ADD CONSTRAINT project_tags_project_task_rel_pkey PRIMARY KEY (project_task_id, project_tags_id);
ALTER TABLE ONLY project_task_activity
    ADD CONSTRAINT project_task_activity_pkey PRIMARY KEY (id);
ALTER TABLE ONLY project_task_attachment_ids_rel
    ADD CONSTRAINT project_task_attachment_ids_rel_pkey PRIMARY KEY (project_task_id, ir_attachment_id);
ALTER TABLE ONLY project_task_follower_rel
    ADD CONSTRAINT project_task_follower_rel_pkey PRIMARY KEY (res_id, user_id);
ALTER TABLE ONLY project_task_message_attachment_ids_rel
    ADD CONSTRAINT project_task_message_attachment_ids_rel_pkey PRIMARY KEY (project_task_message_id, ir_attachment_id);
ALTER TABLE ONLY project_task_message
    ADD CONSTRAINT project_task_message_pkey PRIMARY KEY (id);
ALTER TABLE ONLY project_task
    ADD CONSTRAINT project_task_pkey PRIMARY KEY (id);
ALTER TABLE ONLY project_task_res_users_rel
    ADD CONSTRAINT project_task_res_users_rel_pkey PRIMARY KEY (project_task_id, res_users_id);
ALTER TABLE ONLY project_task_type
    ADD CONSTRAINT project_task_type_pkey PRIMARY KEY (id);
ALTER TABLE ONLY rel_server_actions
    ADD CONSTRAINT rel_server_actions_pkey PRIMARY KEY (server_id, action_id);
ALTER TABLE ONLY res_company_background
    ADD CONSTRAINT res_company_background_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_company
    ADD CONSTRAINT res_company_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_company_users_rel
    ADD CONSTRAINT res_company_users_rel_pkey PRIMARY KEY (cid, user_id);
ALTER TABLE ONLY res_country
    ADD CONSTRAINT res_country_code_uniq UNIQUE (code);
COMMENT ON CONSTRAINT res_country_code_uniq ON res_country IS 'strata: UNIQUE ("code")';
ALTER TABLE ONLY res_country
    ADD CONSTRAINT res_country_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_country_state
    ADD CONSTRAINT res_country_state_name_code_uniq UNIQUE (country_id, code);
COMMENT ON CONSTRAINT res_country_state_name_code_uniq ON res_country_state IS 'strata: UNIQUE ("country_id", "code")';
ALTER TABLE ONLY res_country_state
    ADD CONSTRAINT res_country_state_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_currency
    ADD CONSTRAINT res_currency_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_currency_rate
    ADD CONSTRAINT res_currency_rate_currency_rate_unique UNIQUE (currency_id, company_id, name);
COMMENT ON CONSTRAINT res_currency_rate_currency_rate_unique ON res_currency_rate IS 'strata: UNIQUE ("currency_id", "company_id", "name")';
ALTER TABLE ONLY res_currency_rate
    ADD CONSTRAINT res_currency_rate_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_currency
    ADD CONSTRAINT res_currency_unique_name UNIQUE (name);
COMMENT ON CONSTRAINT res_currency_unique_name ON res_currency IS 'strata: UNIQUE ("name")';
ALTER TABLE ONLY res_groups_implied_rel
    ADD CONSTRAINT res_groups_implied_rel_pkey PRIMARY KEY (gid, hid);
ALTER TABLE ONLY res_groups_limit_company_rel
    ADD CONSTRAINT res_groups_limit_company_rel_pkey PRIMARY KEY (limit_id, company_id);
ALTER TABLE ONLY res_groups_limit
    ADD CONSTRAINT res_groups_limit_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_groups_limit
    ADD CONSTRAINT res_groups_limit_user_group_uniq UNIQUE (user_id, group_id);
COMMENT ON CONSTRAINT res_groups_limit_user_group_uniq ON res_groups_limit IS 'strata: UNIQUE ("user_id", "group_id")';
ALTER TABLE ONLY res_groups
    ADD CONSTRAINT res_groups_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_groups_privilege
    ADD CONSTRAINT res_groups_privilege_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_groups_users_rel
    ADD CONSTRAINT res_groups_users_rel_pkey PRIMARY KEY (uid, gid);
ALTER TABLE ONLY res_partner_activity
    ADD CONSTRAINT res_partner_activity_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_partner_attachment_ids_rel
    ADD CONSTRAINT res_partner_attachment_ids_rel_pkey PRIMARY KEY (res_partner_id, ir_attachment_id);
ALTER TABLE ONLY res_partner_company_rel
    ADD CONSTRAINT res_partner_company_rel_pkey PRIMARY KEY (partner_id, company_id);
ALTER TABLE ONLY res_partner_follower_rel
    ADD CONSTRAINT res_partner_follower_rel_pkey PRIMARY KEY (res_id, user_id);
ALTER TABLE ONLY res_partner_message_attachment_ids_rel
    ADD CONSTRAINT res_partner_message_attachment_ids_rel_pkey PRIMARY KEY (res_partner_message_id, ir_attachment_id);
ALTER TABLE ONLY res_partner_message
    ADD CONSTRAINT res_partner_message_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_partner
    ADD CONSTRAINT res_partner_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_partner_res_partner_tag_rel
    ADD CONSTRAINT res_partner_res_partner_tag_rel_pkey PRIMARY KEY (res_partner_id, res_partner_tag_id);
ALTER TABLE ONLY res_partner_tag
    ADD CONSTRAINT res_partner_tag_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_users_agent_app
    ADD CONSTRAINT res_users_agent_app_agent_app_uniq UNIQUE (agent_id, app);
COMMENT ON CONSTRAINT res_users_agent_app_agent_app_uniq ON res_users_agent_app IS 'strata: UNIQUE ("agent_id", "app")';
ALTER TABLE ONLY res_users_agent_app
    ADD CONSTRAINT res_users_agent_app_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_users_agent_deed
    ADD CONSTRAINT res_users_agent_deed_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_users_agent
    ADD CONSTRAINT res_users_agent_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_users_apikeys
    ADD CONSTRAINT res_users_apikeys_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_users_history
    ADD CONSTRAINT res_users_history_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_users
    ADD CONSTRAINT res_users_login_key UNIQUE (login);
COMMENT ON CONSTRAINT res_users_login_key ON res_users IS 'strata: UNIQUE ("login")';
ALTER TABLE ONLY res_users_passkey_answered
    ADD CONSTRAINT res_users_passkey_answered_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_users_passkey_answered
    ADD CONSTRAINT res_users_passkey_answered_question_uniq UNIQUE (question);
COMMENT ON CONSTRAINT res_users_passkey_answered_question_uniq ON res_users_passkey_answered IS 'strata: UNIQUE ("question")';
ALTER TABLE ONLY res_users_passkey
    ADD CONSTRAINT res_users_passkey_credential_uniq UNIQUE (credential_id);
COMMENT ON CONSTRAINT res_users_passkey_credential_uniq ON res_users_passkey IS 'strata: UNIQUE ("credential_id")';
ALTER TABLE ONLY res_users_passkey
    ADD CONSTRAINT res_users_passkey_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_users_password_link
    ADD CONSTRAINT res_users_password_link_key_hash_uniq UNIQUE (key_hash);
COMMENT ON CONSTRAINT res_users_password_link_key_hash_uniq ON res_users_password_link IS 'strata: UNIQUE ("key_hash")';
ALTER TABLE ONLY res_users_password_link
    ADD CONSTRAINT res_users_password_link_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_users
    ADD CONSTRAINT res_users_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_users_session
    ADD CONSTRAINT res_users_session_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_users_session
    ADD CONSTRAINT res_users_session_token_hash_uniq UNIQUE (token_hash);
COMMENT ON CONSTRAINT res_users_session_token_hash_uniq ON res_users_session IS 'strata: UNIQUE ("token_hash")';
ALTER TABLE ONLY res_users_twofactor
    ADD CONSTRAINT res_users_twofactor_pkey PRIMARY KEY (id);
ALTER TABLE ONLY res_users_twofactor
    ADD CONSTRAINT res_users_twofactor_user_uniq UNIQUE (user_id);
COMMENT ON CONSTRAINT res_users_twofactor_user_uniq ON res_users_twofactor IS 'strata: UNIQUE ("user_id")';
ALTER TABLE ONLY resource_calendar_attendance
    ADD CONSTRAINT resource_calendar_attendance_pkey PRIMARY KEY (id);
ALTER TABLE ONLY resource_calendar_leaves
    ADD CONSTRAINT resource_calendar_leaves_pkey PRIMARY KEY (id);
ALTER TABLE ONLY resource_calendar
    ADD CONSTRAINT resource_calendar_pkey PRIMARY KEY (id);
ALTER TABLE ONLY rule_group_forbid_rel
    ADD CONSTRAINT rule_group_forbid_rel_pkey PRIMARY KEY (group_id, rule_group_id);
ALTER TABLE ONLY rule_group_rel
    ADD CONSTRAINT rule_group_rel_pkey PRIMARY KEY (group_id, rule_group_id);
ALTER TABLE ONLY rule_group_remove_rel
    ADD CONSTRAINT rule_group_remove_rel_pkey PRIMARY KEY (group_id, rule_group_id);
ALTER TABLE ONLY sale_order_activity
    ADD CONSTRAINT sale_order_activity_pkey PRIMARY KEY (id);
ALTER TABLE ONLY sale_order_attachment_ids_rel
    ADD CONSTRAINT sale_order_attachment_ids_rel_pkey PRIMARY KEY (sale_order_id, ir_attachment_id);
ALTER TABLE ONLY sale_order_follower_rel
    ADD CONSTRAINT sale_order_follower_rel_pkey PRIMARY KEY (res_id, user_id);
ALTER TABLE ONLY sale_order_line
    ADD CONSTRAINT sale_order_line_pkey PRIMARY KEY (id);
ALTER TABLE ONLY sale_order_message_attachment_ids_rel
    ADD CONSTRAINT sale_order_message_attachment_ids_rel_pkey PRIMARY KEY (sale_order_message_id, ir_attachment_id);
ALTER TABLE ONLY sale_order_message
    ADD CONSTRAINT sale_order_message_pkey PRIMARY KEY (id);
ALTER TABLE ONLY sale_order
    ADD CONSTRAINT sale_order_pkey PRIMARY KEY (id);
ALTER TABLE ONLY strata_app
    ADD CONSTRAINT strata_app_pkey PRIMARY KEY (name);
ALTER TABLE ONLY strata_change
    ADD CONSTRAINT strata_change_pkey PRIMARY KEY (transaction);
ALTER TABLE ONLY strata_moved_column
    ADD CONSTRAINT strata_moved_column_pkey PRIMARY KEY (table_name, from_column, to_column);
ALTER TABLE ONLY strata_secret
    ADD CONSTRAINT strata_secret_pkey PRIMARY KEY (name);
ALTER TABLE ONLY task_dependencies_rel
    ADD CONSTRAINT task_dependencies_rel_pkey PRIMARY KEY (task_id, depends_on_id);
CREATE INDEX fetchmail_server_permission_id_idx ON fetchmail_server USING btree (permission_id);
CREATE INDEX fetchmail_server_provider_id_idx ON fetchmail_server USING btree (provider_id);
CREATE INDEX helpdesk_sla_exclude_stage_rel_stage_id_idx ON helpdesk_sla_exclude_stage_rel USING btree (stage_id);
CREATE INDEX helpdesk_sla_helpdesk_tag_rel_helpdesk_tag_id_idx ON helpdesk_sla_helpdesk_tag_rel USING btree (helpdesk_tag_id);
CREATE INDEX helpdesk_sla_res_partner_rel_res_partner_id_idx ON helpdesk_sla_res_partner_rel USING btree (res_partner_id);
CREATE INDEX helpdesk_sla_stage_id_idx ON helpdesk_sla USING btree (stage_id);
CREATE INDEX helpdesk_sla_status_deadline_idx ON helpdesk_sla_status USING btree (deadline);
CREATE INDEX helpdesk_sla_status_sla_id_idx ON helpdesk_sla_status USING btree (sla_id);
CREATE INDEX helpdesk_sla_status_status_idx ON helpdesk_sla_status USING btree (status);
CREATE INDEX helpdesk_sla_status_team_id_idx ON helpdesk_sla_status USING btree (team_id);
CREATE INDEX helpdesk_sla_status_ticket_id_idx ON helpdesk_sla_status USING btree (ticket_id);
CREATE INDEX helpdesk_sla_status_user_id_idx ON helpdesk_sla_status USING btree (user_id);
CREATE INDEX helpdesk_sla_team_id_idx ON helpdesk_sla USING btree (team_id);
CREATE INDEX helpdesk_stage_helpdesk_team_rel_helpdesk_team_id_idx ON helpdesk_stage_helpdesk_team_rel USING btree (helpdesk_team_id);
CREATE INDEX helpdesk_stage_template_id_idx ON helpdesk_stage USING btree (template_id);
CREATE INDEX helpdesk_tag_assignment_res_users_rel_res_users_id_idx ON helpdesk_tag_assignment_res_users_rel USING btree (res_users_id);
CREATE INDEX helpdesk_tag_assignment_tag_id_idx ON helpdesk_tag_assignment USING btree (tag_id);
CREATE INDEX helpdesk_tag_assignment_team_id_idx ON helpdesk_tag_assignment USING btree (team_id);
CREATE INDEX helpdesk_tag_helpdesk_ticket_rel_helpdesk_tag_id_idx ON helpdesk_tag_helpdesk_ticket_rel USING btree (helpdesk_tag_id);
CREATE INDEX helpdesk_team_alias_id_idx ON helpdesk_team USING btree (alias_id);
CREATE INDEX helpdesk_team_attachment_ids_rel_ir_attachment_id_idx ON helpdesk_team_attachment_ids_rel USING btree (ir_attachment_id);
CREATE INDEX helpdesk_team_company_id_idx ON helpdesk_team USING btree (company_id);
CREATE INDEX helpdesk_team_follower_rel_user_id_idx ON helpdesk_team_follower_rel USING btree (user_id);
CREATE INDEX helpdesk_team_from_stage_rel_stage_id_idx ON helpdesk_team_from_stage_rel USING btree (stage_id);
CREATE INDEX helpdesk_team_message_attachment_ids_rel_ir_attachment_id_idx ON helpdesk_team_message_attachment_ids_rel USING btree (ir_attachment_id);
CREATE INDEX helpdesk_team_message_author_id_idx ON helpdesk_team_message USING btree (author_id);
CREATE INDEX helpdesk_team_message_partner_id_idx ON helpdesk_team_message USING btree (partner_id);
CREATE INDEX helpdesk_team_message_res_id_idx ON helpdesk_team_message USING btree (res_id);
CREATE INDEX helpdesk_team_res_users_rel_res_users_id_idx ON helpdesk_team_res_users_rel USING btree (res_users_id);
CREATE INDEX helpdesk_team_resource_calendar_id_idx ON helpdesk_team USING btree (resource_calendar_id);
CREATE INDEX helpdesk_team_to_stage_id_idx ON helpdesk_team USING btree (to_stage_id);
CREATE INDEX helpdesk_ticket_activity_activity_type_id_idx ON helpdesk_ticket_activity USING btree (activity_type_id);
CREATE INDEX helpdesk_ticket_activity_date_deadline_idx ON helpdesk_ticket_activity USING btree (date_deadline);
CREATE INDEX helpdesk_ticket_activity_res_id_idx ON helpdesk_ticket_activity USING btree (res_id);
CREATE INDEX helpdesk_ticket_activity_user_id_idx ON helpdesk_ticket_activity USING btree (user_id);
CREATE INDEX helpdesk_ticket_attachment_ids_rel_ir_attachment_id_idx ON helpdesk_ticket_attachment_ids_rel USING btree (ir_attachment_id);
CREATE INDEX helpdesk_ticket_close_date_idx ON helpdesk_ticket USING btree (close_date);
CREATE INDEX helpdesk_ticket_company_id_idx ON helpdesk_ticket USING btree (company_id);
CREATE INDEX helpdesk_ticket_date_last_stage_update_idx ON helpdesk_ticket USING btree (date_last_stage_update);
CREATE INDEX helpdesk_ticket_follower_rel_user_id_idx ON helpdesk_ticket_follower_rel USING btree (user_id);
CREATE INDEX helpdesk_ticket_message_attachment_ids_rel_ir_attachment_id_idx ON helpdesk_ticket_message_attachment_ids_rel USING btree (ir_attachment_id);
CREATE INDEX helpdesk_ticket_message_author_id_idx ON helpdesk_ticket_message USING btree (author_id);
CREATE INDEX helpdesk_ticket_message_partner_id_idx ON helpdesk_ticket_message USING btree (partner_id);
CREATE INDEX helpdesk_ticket_message_res_id_idx ON helpdesk_ticket_message USING btree (res_id);
CREATE INDEX helpdesk_ticket_name_idx ON helpdesk_ticket USING btree (name);
CREATE INDEX helpdesk_ticket_name_part_idx ON helpdesk_ticket USING gin (name public.gin_trgm_ops);
CREATE INDEX helpdesk_ticket_opened_on_idx ON helpdesk_ticket USING btree (opened_on);
CREATE INDEX helpdesk_ticket_partner_email_idx ON helpdesk_ticket USING btree (partner_email);
CREATE INDEX helpdesk_ticket_partner_id_idx ON helpdesk_ticket USING btree (partner_id);
CREATE INDEX helpdesk_ticket_priority_idx ON helpdesk_ticket USING btree (priority);
CREATE INDEX helpdesk_ticket_rating_date_idx ON helpdesk_ticket USING btree (rating_date);
CREATE INDEX helpdesk_ticket_rating_idx ON helpdesk_ticket USING btree (rating);
CREATE INDEX helpdesk_ticket_sla_deadline_idx ON helpdesk_ticket USING btree (sla_deadline);
CREATE INDEX helpdesk_ticket_sla_state_idx ON helpdesk_ticket USING btree (sla_state);
CREATE INDEX helpdesk_ticket_stage_id_idx ON helpdesk_ticket USING btree (stage_id);
CREATE INDEX helpdesk_ticket_team_id_idx ON helpdesk_ticket USING btree (team_id);
CREATE INDEX helpdesk_ticket_ticket_ref_idx ON helpdesk_ticket USING btree (ticket_ref);
CREATE INDEX helpdesk_ticket_user_id_idx ON helpdesk_ticket USING btree (user_id);
CREATE INDEX ir_acme_challenge_token_idx ON ir_acme_challenge USING btree (token);
CREATE INDEX ir_act_server_binding_model_id_idx ON ir_act_server USING btree (binding_model_id);
CREATE INDEX ir_act_server_group_rel_gid_idx ON ir_act_server_group_rel USING btree (gid);
CREATE INDEX ir_act_server_model_id_idx ON ir_act_server USING btree (model_id);
CREATE INDEX ir_act_window_search_view_id_idx ON ir_act_window USING btree (search_view_id);
CREATE INDEX ir_act_window_view_id_idx ON ir_act_window USING btree (view_id);
CREATE INDEX ir_attachment_res_id_idx ON ir_attachment USING btree (res_id);
CREATE INDEX ir_config_parameter_key_idx ON ir_config_parameter USING btree (key);
CREATE INDEX ir_cron_trigger_call_at_idx ON ir_cron_trigger USING btree (call_at);
CREATE INDEX ir_cron_trigger_cron_id_idx ON ir_cron_trigger USING btree (cron_id);
CREATE INDEX ir_deletion_job_id_idx ON ir_deletion USING btree (job_id);
CREATE INDEX ir_deletion_record_deletion_id_idx ON ir_deletion_record USING btree (deletion_id);
CREATE INDEX ir_deletion_record_res_id_idx ON ir_deletion_record USING btree (res_id);
CREATE INDEX ir_filters_company_id_idx ON ir_filters USING btree (company_id);
CREATE INDEX ir_filters_model_id_idx ON ir_filters USING btree (model_id);
CREATE INDEX ir_filters_res_users_rel_user_id_idx ON ir_filters_res_users_rel USING btree (user_id);
CREATE INDEX ir_filters_user_id_idx ON ir_filters USING btree (user_id);
CREATE INDEX ir_job_activity_activity_type_id_idx ON ir_job_activity USING btree (activity_type_id);
CREATE INDEX ir_job_activity_date_deadline_idx ON ir_job_activity USING btree (date_deadline);
CREATE INDEX ir_job_activity_res_id_idx ON ir_job_activity USING btree (res_id);
CREATE INDEX ir_job_activity_user_id_idx ON ir_job_activity USING btree (user_id);
CREATE INDEX ir_job_cron_id_idx ON ir_job USING btree (cron_id);
CREATE INDEX ir_job_nextcall_idx ON ir_job USING btree (nextcall);
CREATE INDEX ir_job_state_idx ON ir_job USING btree (state);
CREATE INDEX ir_job_user_id_idx ON ir_job USING btree (user_id);
CREATE INDEX ir_mail_server_permission_id_idx ON ir_mail_server USING btree (permission_id);
CREATE INDEX ir_mail_server_provider_id_idx ON ir_mail_server USING btree (provider_id);
CREATE INDEX ir_model_access_group_id_idx ON ir_model_access USING btree (group_id);
CREATE INDEX ir_model_access_model_id_idx ON ir_model_access USING btree (model_id);
CREATE INDEX ir_model_access_name_idx ON ir_model_access USING btree (name);
CREATE INDEX ir_model_data_model_idx ON ir_model_data USING btree (model);
CREATE INDEX ir_model_data_module_idx ON ir_model_data USING btree (module);
CREATE INDEX ir_model_data_name_idx ON ir_model_data USING btree (name);
CREATE INDEX ir_model_data_res_id_idx ON ir_model_data USING btree (res_id);
CREATE INDEX ir_model_model_idx ON ir_model USING btree (model);
CREATE INDEX ir_module_module_name_idx ON ir_module_module USING btree (name);
CREATE INDEX ir_module_module_state_idx ON ir_module_module USING btree (state);
CREATE INDEX ir_notice_attachment_ids_rel_ir_attachment_id_idx ON ir_notice_attachment_ids_rel USING btree (ir_attachment_id);
CREATE INDEX ir_notice_done_idx ON ir_notice USING btree (done);
CREATE INDEX ir_notice_follower_rel_user_id_idx ON ir_notice_follower_rel USING btree (user_id);
CREATE INDEX ir_notice_key_idx ON ir_notice USING btree (key);
CREATE INDEX ir_notice_kind_idx ON ir_notice USING btree (kind);
CREATE INDEX ir_notice_message_attachment_ids_rel_ir_attachment_id_idx ON ir_notice_message_attachment_ids_rel USING btree (ir_attachment_id);
CREATE INDEX ir_notice_message_author_id_idx ON ir_notice_message USING btree (author_id);
CREATE INDEX ir_notice_message_partner_id_idx ON ir_notice_message USING btree (partner_id);
CREATE INDEX ir_notice_message_res_id_idx ON ir_notice_message USING btree (res_id);
CREATE INDEX ir_open_link_key_hash_idx ON ir_open_link USING btree (key_hash);
CREATE INDEX ir_open_link_until_idx ON ir_open_link USING btree (until);
CREATE INDEX ir_printer_company_id_idx ON ir_printer USING btree (company_id);
CREATE INDEX ir_printer_job_document_id_idx ON ir_printer_job USING btree (document_id);
CREATE INDEX ir_printer_job_printer_id_idx ON ir_printer_job USING btree (printer_id);
CREATE INDEX ir_printer_res_users_rel_user_id_idx ON ir_printer_res_users_rel USING btree (user_id);
CREATE INDEX ir_printer_station_user_id_idx ON ir_printer USING btree (station_user_id);
CREATE INDEX ir_rule_model_id_idx ON ir_rule USING btree (model_id);
CREATE INDEX ir_rule_name_idx ON ir_rule USING btree (name);
CREATE INDEX ir_sequence_code_idx ON ir_sequence USING btree (code);
CREATE INDEX ir_sequence_company_id_idx ON ir_sequence USING btree (company_id);
CREATE INDEX ir_setting_app_idx ON ir_setting USING btree (app);
CREATE INDEX ir_setting_company_id_idx ON ir_setting USING btree (company_id);
CREATE INDEX ir_setting_key_idx ON ir_setting USING btree (key);
CREATE INDEX ir_setting_user_id_idx ON ir_setting USING btree (user_id);
CREATE INDEX ir_ui_menu_group_rel_gid_idx ON ir_ui_menu_group_rel USING btree (gid);
CREATE INDEX ir_ui_menu_parent_id_idx ON ir_ui_menu USING btree (parent_id);
CREATE INDEX ir_ui_view_inherit_id_idx ON ir_ui_view USING btree (inherit_id);
CREATE INDEX ir_ui_view_key_idx ON ir_ui_view USING btree (key);
CREATE INDEX ir_ui_view_model_idx ON ir_ui_view USING btree (model);
CREATE INDEX loyalty_card_partner_id_idx ON loyalty_card USING btree (partner_id);
CREATE INDEX mail_alias_company_id_idx ON mail_alias USING btree (company_id);
CREATE INDEX mail_mail_author_id_idx ON mail_mail USING btree (author_id);
CREATE INDEX mail_mail_mailbox_id_idx ON mail_mail USING btree (mailbox_id);
CREATE INDEX mail_mail_message_id_idx ON mail_mail USING btree (message_id);
CREATE INDEX mail_mail_message_ref_idx ON mail_mail USING btree (message_ref);
CREATE INDEX mail_mail_partner_id_idx ON mail_mail USING btree (partner_id);
CREATE INDEX mail_mail_res_id_idx ON mail_mail USING btree (res_id);
CREATE INDEX mail_mail_res_model_idx ON mail_mail USING btree (res_model);
CREATE INDEX mail_mail_send_at_idx ON mail_mail USING btree (send_at);
CREATE INDEX mail_mail_state_idx ON mail_mail USING btree (state);
CREATE INDEX mail_mail_user_id_idx ON mail_mail USING btree (user_id);
CREATE INDEX mail_mailbox_permission_id_idx ON mail_mailbox USING btree (permission_id);
CREATE INDEX mail_mailbox_server_id_idx ON mail_mailbox USING btree (server_id);
CREATE INDEX mail_mailbox_user_id_idx ON mail_mailbox USING btree (user_id);
CREATE INDEX mail_notification_author_id_idx ON mail_notification USING btree (author_id);
CREATE INDEX mail_notification_res_id_idx ON mail_notification USING btree (res_id);
CREATE INDEX mail_notification_user_id_idx ON mail_notification USING btree (user_id);
CREATE INDEX mail_permission_asked_idx ON mail_permission USING btree (asked);
CREATE INDEX mail_permission_provider_id_idx ON mail_permission USING btree (provider_id);
CREATE INDEX mail_permission_user_id_idx ON mail_permission USING btree (user_id);
CREATE INDEX mail_received_attachment_ids_rel_ir_attachment_id_idx ON mail_received_attachment_ids_rel USING btree (ir_attachment_id);
CREATE INDEX mail_received_email_from_idx ON mail_received USING btree (email_from);
CREATE INDEX mail_received_message_ref_idx ON mail_received USING btree (message_ref);
CREATE INDEX mail_received_sorter_id_idx ON mail_received USING btree (sorter_id);
CREATE INDEX mail_received_state_idx ON mail_received USING btree (state);
CREATE INDEX mail_template_other_template_id_idx ON mail_template_other USING btree (template_id);
CREATE INDEX project_project_activity_activity_type_id_idx ON project_project_activity USING btree (activity_type_id);
CREATE INDEX project_project_activity_date_deadline_idx ON project_project_activity USING btree (date_deadline);
CREATE INDEX project_project_activity_res_id_idx ON project_project_activity USING btree (res_id);
CREATE INDEX project_project_activity_user_id_idx ON project_project_activity USING btree (user_id);
CREATE INDEX project_project_attachment_ids_rel_ir_attachment_id_idx ON project_project_attachment_ids_rel USING btree (ir_attachment_id);
CREATE INDEX project_project_company_id_idx ON project_project USING btree (company_id);
CREATE INDEX project_project_follower_rel_user_id_idx ON project_project_follower_rel USING btree (user_id);
CREATE INDEX project_project_message_attachment_ids_rel_ir_attachment_id_idx ON project_project_message_attachment_ids_rel USING btree (ir_attachment_id);
CREATE INDEX project_project_message_author_id_idx ON project_project_message USING btree (author_id);
CREATE INDEX project_project_message_partner_id_idx ON project_project_message USING btree (partner_id);
CREATE INDEX project_project_message_res_id_idx ON project_project_message USING btree (res_id);
CREATE INDEX project_project_name_part_idx ON project_project USING gin (name public.gin_trgm_ops);
CREATE INDEX project_project_partner_id_idx ON project_project USING btree (partner_id);
CREATE INDEX project_project_project_tags_rel_project_tags_id_idx ON project_project_project_tags_rel USING btree (project_tags_id);
CREATE INDEX project_project_project_task_type_rel_project_project_id_idx ON project_project_project_task_type_rel USING btree (project_project_id);
CREATE INDEX project_project_res_users_rel_res_users_id_idx ON project_project_res_users_rel USING btree (res_users_id);
CREATE INDEX project_project_user_id_idx ON project_project USING btree (user_id);
CREATE INDEX project_tags_project_task_rel_project_tags_id_idx ON project_tags_project_task_rel USING btree (project_tags_id);
CREATE INDEX project_task_activity_activity_type_id_idx ON project_task_activity USING btree (activity_type_id);
CREATE INDEX project_task_activity_date_deadline_idx ON project_task_activity USING btree (date_deadline);
CREATE INDEX project_task_activity_res_id_idx ON project_task_activity USING btree (res_id);
CREATE INDEX project_task_activity_user_id_idx ON project_task_activity USING btree (user_id);
CREATE INDEX project_task_attachment_ids_rel_ir_attachment_id_idx ON project_task_attachment_ids_rel USING btree (ir_attachment_id);
CREATE INDEX project_task_company_id_idx ON project_task USING btree (company_id);
CREATE INDEX project_task_date_deadline_idx ON project_task USING btree (date_deadline);
CREATE INDEX project_task_displayed_image_id_idx ON project_task USING btree (displayed_image_id);
CREATE INDEX project_task_follower_rel_user_id_idx ON project_task_follower_rel USING btree (user_id);
CREATE INDEX project_task_message_attachment_ids_rel_ir_attachment_id_idx ON project_task_message_attachment_ids_rel USING btree (ir_attachment_id);
CREATE INDEX project_task_message_author_id_idx ON project_task_message USING btree (author_id);
CREATE INDEX project_task_message_partner_id_idx ON project_task_message USING btree (partner_id);
CREATE INDEX project_task_message_res_id_idx ON project_task_message USING btree (res_id);
CREATE INDEX project_task_name_idx ON project_task USING btree (name);
CREATE INDEX project_task_name_part_idx ON project_task USING gin (name public.gin_trgm_ops);
CREATE INDEX project_task_parent_id_idx ON project_task USING btree (parent_id);
CREATE INDEX project_task_partner_id_idx ON project_task USING btree (partner_id);
CREATE INDEX project_task_planned_date_begin_idx ON project_task USING btree (planned_date_begin);
CREATE INDEX project_task_priority_idx ON project_task USING btree (priority);
CREATE INDEX project_task_project_id_idx ON project_task USING btree (project_id);
CREATE INDEX project_task_res_users_rel_res_users_id_idx ON project_task_res_users_rel USING btree (res_users_id);
CREATE INDEX project_task_stage_id_idx ON project_task USING btree (stage_id);
CREATE INDEX project_task_state_idx ON project_task USING btree (state);
CREATE INDEX rel_server_actions_action_id_idx ON rel_server_actions USING btree (action_id);
CREATE INDEX res_company_background_company_id_idx ON res_company_background USING btree (company_id);
CREATE INDEX res_company_background_image_idx ON res_company_background USING btree (image);
CREATE INDEX res_company_currency_id_idx ON res_company USING btree (currency_id);
CREATE INDEX res_company_logo_idx ON res_company USING btree (logo);
CREATE INDEX res_company_parent_id_idx ON res_company USING btree (parent_id);
CREATE INDEX res_company_partner_id_idx ON res_company USING btree (partner_id);
CREATE INDEX res_company_resource_calendar_id_idx ON res_company USING btree (resource_calendar_id);
CREATE INDEX res_company_users_rel_user_id_idx ON res_company_users_rel USING btree (user_id);
CREATE INDEX res_country_state_country_id_idx ON res_country_state USING btree (country_id);
CREATE INDEX res_currency_rate_company_id_idx ON res_currency_rate USING btree (company_id);
CREATE INDEX res_currency_rate_currency_id_idx ON res_currency_rate USING btree (currency_id);
CREATE INDEX res_currency_rate_name_idx ON res_currency_rate USING btree (name);
CREATE INDEX res_groups_implied_rel_hid_idx ON res_groups_implied_rel USING btree (hid);
CREATE INDEX res_groups_limit_company_rel_company_id_idx ON res_groups_limit_company_rel USING btree (company_id);
CREATE INDEX res_groups_limit_group_id_idx ON res_groups_limit USING btree (group_id);
CREATE INDEX res_groups_limit_user_id_idx ON res_groups_limit USING btree (user_id);
CREATE INDEX res_groups_privilege_id_idx ON res_groups USING btree (privilege_id);
CREATE INDEX res_groups_users_rel_gid_idx ON res_groups_users_rel USING btree (gid);
CREATE INDEX res_partner_activity_activity_type_id_idx ON res_partner_activity USING btree (activity_type_id);
CREATE INDEX res_partner_activity_date_deadline_idx ON res_partner_activity USING btree (date_deadline);
CREATE INDEX res_partner_activity_res_id_idx ON res_partner_activity USING btree (res_id);
CREATE INDEX res_partner_activity_user_id_idx ON res_partner_activity USING btree (user_id);
CREATE INDEX res_partner_attachment_ids_rel_ir_attachment_id_idx ON res_partner_attachment_ids_rel USING btree (ir_attachment_id);
CREATE INDEX res_partner_company_rel_company_id_idx ON res_partner_company_rel USING btree (company_id);
CREATE INDEX res_partner_country_id_idx ON res_partner USING btree (country_id);
CREATE INDEX res_partner_email_part_idx ON res_partner USING gin (email public.gin_trgm_ops);
CREATE INDEX res_partner_follower_rel_user_id_idx ON res_partner_follower_rel USING btree (user_id);
CREATE INDEX res_partner_image_1920_idx ON res_partner USING btree (image_1920);
CREATE INDEX res_partner_message_attachment_ids_rel_ir_attachment_id_idx ON res_partner_message_attachment_ids_rel USING btree (ir_attachment_id);
CREATE INDEX res_partner_message_author_id_idx ON res_partner_message USING btree (author_id);
CREATE INDEX res_partner_message_partner_id_idx ON res_partner_message USING btree (partner_id);
CREATE INDEX res_partner_message_res_id_idx ON res_partner_message USING btree (res_id);
CREATE INDEX res_partner_name_idx ON res_partner USING btree (name);
CREATE INDEX res_partner_name_part_idx ON res_partner USING gin (name public.gin_trgm_ops);
CREATE INDEX res_partner_parent_id_idx ON res_partner USING btree (parent_id);
CREATE INDEX res_partner_res_partner_tag_rel_res_partner_tag_id_idx ON res_partner_res_partner_tag_rel USING btree (res_partner_tag_id);
CREATE INDEX res_partner_state_id_idx ON res_partner USING btree (state_id);
CREATE INDEX res_users_agent_app_agent_id_idx ON res_users_agent_app USING btree (agent_id);
CREATE INDEX res_users_agent_deed_agent_id_idx ON res_users_agent_deed USING btree (agent_id);
CREATE INDEX res_users_agent_index_idx ON res_users_agent USING btree (index);
CREATE INDEX res_users_agent_user_id_idx ON res_users_agent USING btree (user_id);
CREATE INDEX res_users_apikeys_index_idx ON res_users_apikeys USING btree (index);
CREATE INDEX res_users_apikeys_user_id_idx ON res_users_apikeys USING btree (user_id);
CREATE INDEX res_users_company_id_idx ON res_users USING btree (company_id);
CREATE INDEX res_users_history_by_id_idx ON res_users_history USING btree (by_id);
CREATE INDEX res_users_history_user_id_idx ON res_users_history USING btree (user_id);
CREATE INDEX res_users_partner_id_idx ON res_users USING btree (partner_id);
CREATE INDEX res_users_passkey_answered_ends_idx ON res_users_passkey_answered USING btree (ends);
CREATE INDEX res_users_passkey_user_id_idx ON res_users_passkey USING btree (user_id);
CREATE INDEX res_users_password_link_expires_idx ON res_users_password_link USING btree (expires);
CREATE INDEX res_users_password_link_user_id_idx ON res_users_password_link USING btree (user_id);
CREATE INDEX res_users_session_device_id_idx ON res_users_session USING btree (device_id);
CREATE INDEX res_users_session_expires_idx ON res_users_session USING btree (expires);
CREATE INDEX res_users_session_passkey_id_idx ON res_users_session USING btree (passkey_id);
CREATE INDEX res_users_session_user_id_idx ON res_users_session USING btree (user_id);
CREATE INDEX res_users_twofactor_user_id_idx ON res_users_twofactor USING btree (user_id);
CREATE INDEX resource_calendar_attendance_calendar_id_idx ON resource_calendar_attendance USING btree (calendar_id);
CREATE INDEX resource_calendar_company_id_idx ON resource_calendar USING btree (company_id);
CREATE INDEX resource_calendar_leaves_calendar_id_idx ON resource_calendar_leaves USING btree (calendar_id);
CREATE INDEX rule_group_forbid_rel_rule_group_id_idx ON rule_group_forbid_rel USING btree (rule_group_id);
CREATE INDEX rule_group_rel_rule_group_id_idx ON rule_group_rel USING btree (rule_group_id);
CREATE INDEX rule_group_remove_rel_rule_group_id_idx ON rule_group_remove_rel USING btree (rule_group_id);
CREATE INDEX sale_order_activity_activity_type_id_idx ON sale_order_activity USING btree (activity_type_id);
CREATE INDEX sale_order_activity_date_deadline_idx ON sale_order_activity USING btree (date_deadline);
CREATE INDEX sale_order_activity_res_id_idx ON sale_order_activity USING btree (res_id);
CREATE INDEX sale_order_activity_user_id_idx ON sale_order_activity USING btree (user_id);
CREATE INDEX sale_order_attachment_ids_rel_ir_attachment_id_idx ON sale_order_attachment_ids_rel USING btree (ir_attachment_id);
CREATE INDEX sale_order_company_id_idx ON sale_order USING btree (company_id);
CREATE INDEX sale_order_follower_rel_user_id_idx ON sale_order_follower_rel USING btree (user_id);
CREATE INDEX sale_order_line_order_id_idx ON sale_order_line USING btree (order_id);
CREATE INDEX sale_order_message_attachment_ids_rel_ir_attachment_id_idx ON sale_order_message_attachment_ids_rel USING btree (ir_attachment_id);
CREATE INDEX sale_order_message_author_id_idx ON sale_order_message USING btree (author_id);
CREATE INDEX sale_order_message_partner_id_idx ON sale_order_message USING btree (partner_id);
CREATE INDEX sale_order_message_res_id_idx ON sale_order_message USING btree (res_id);
CREATE INDEX sale_order_name_part_idx ON sale_order USING gin (name public.gin_trgm_ops);
CREATE INDEX sale_order_partner_id_idx ON sale_order USING btree (partner_id);
CREATE INDEX sale_order_user_id_idx ON sale_order USING btree (user_id);
CREATE INDEX task_dependencies_rel_depends_on_id_idx ON task_dependencies_rel USING btree (depends_on_id);
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OR TRUNCATE ON ir_deletion FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OR TRUNCATE ON ir_model FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OR TRUNCATE ON ir_model_access FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OR TRUNCATE ON ir_model_data FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OR TRUNCATE ON ir_rule FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OR TRUNCATE ON ir_setting FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OF active, parent_id OR TRUNCATE ON res_company FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OR TRUNCATE ON res_company_users_rel FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OR TRUNCATE ON res_groups FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OR TRUNCATE ON res_groups_implied_rel FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OR TRUNCATE ON res_groups_limit FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OR TRUNCATE ON res_groups_limit_company_rel FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OR TRUNCATE ON res_groups_users_rel FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OF active, company_id, partner_id OR TRUNCATE ON res_users FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OR TRUNCATE ON rule_group_forbid_rel FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OR TRUNCATE ON rule_group_rel FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
CREATE TRIGGER strata_change AFTER INSERT OR DELETE OR UPDATE OR TRUNCATE ON rule_group_remove_rel FOR EACH STATEMENT EXECUTE FUNCTION strata_note_change();
ALTER TABLE ONLY fetchmail_server
    ADD CONSTRAINT fetchmail_server_permission_id_fkey FOREIGN KEY (permission_id) REFERENCES mail_permission(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY fetchmail_server
    ADD CONSTRAINT fetchmail_server_provider_id_fkey FOREIGN KEY (provider_id) REFERENCES mail_provider(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY helpdesk_sla_exclude_stage_rel
    ADD CONSTRAINT helpdesk_sla_exclude_stage_rel_sla_id_fkey FOREIGN KEY (sla_id) REFERENCES helpdesk_sla(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_sla_exclude_stage_rel
    ADD CONSTRAINT helpdesk_sla_exclude_stage_rel_stage_id_fkey FOREIGN KEY (stage_id) REFERENCES helpdesk_stage(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_sla_helpdesk_tag_rel
    ADD CONSTRAINT helpdesk_sla_helpdesk_tag_rel_helpdesk_sla_id_fkey FOREIGN KEY (helpdesk_sla_id) REFERENCES helpdesk_sla(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_sla_helpdesk_tag_rel
    ADD CONSTRAINT helpdesk_sla_helpdesk_tag_rel_helpdesk_tag_id_fkey FOREIGN KEY (helpdesk_tag_id) REFERENCES helpdesk_tag(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_sla_res_partner_rel
    ADD CONSTRAINT helpdesk_sla_res_partner_rel_helpdesk_sla_id_fkey FOREIGN KEY (helpdesk_sla_id) REFERENCES helpdesk_sla(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_sla_res_partner_rel
    ADD CONSTRAINT helpdesk_sla_res_partner_rel_res_partner_id_fkey FOREIGN KEY (res_partner_id) REFERENCES res_partner(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_sla
    ADD CONSTRAINT helpdesk_sla_stage_id_fkey FOREIGN KEY (stage_id) REFERENCES helpdesk_stage(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_sla_status
    ADD CONSTRAINT helpdesk_sla_status_sla_id_fkey FOREIGN KEY (sla_id) REFERENCES helpdesk_sla(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_sla_status
    ADD CONSTRAINT helpdesk_sla_status_team_id_fkey FOREIGN KEY (team_id) REFERENCES helpdesk_team(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY helpdesk_sla_status
    ADD CONSTRAINT helpdesk_sla_status_ticket_id_fkey FOREIGN KEY (ticket_id) REFERENCES helpdesk_ticket(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_sla_status
    ADD CONSTRAINT helpdesk_sla_status_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY helpdesk_sla
    ADD CONSTRAINT helpdesk_sla_team_id_fkey FOREIGN KEY (team_id) REFERENCES helpdesk_team(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_stage_helpdesk_team_rel
    ADD CONSTRAINT helpdesk_stage_helpdesk_team_rel_helpdesk_stage_id_fkey FOREIGN KEY (helpdesk_stage_id) REFERENCES helpdesk_stage(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_stage_helpdesk_team_rel
    ADD CONSTRAINT helpdesk_stage_helpdesk_team_rel_helpdesk_team_id_fkey FOREIGN KEY (helpdesk_team_id) REFERENCES helpdesk_team(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_stage
    ADD CONSTRAINT helpdesk_stage_template_id_fkey FOREIGN KEY (template_id) REFERENCES mail_template(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY helpdesk_tag_assignment_res_users_rel
    ADD CONSTRAINT helpdesk_tag_assignment_res_users_rel_helpdesk_tag_ass_a0bc0c58 FOREIGN KEY (helpdesk_tag_assignment_id) REFERENCES helpdesk_tag_assignment(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_tag_assignment_res_users_rel
    ADD CONSTRAINT helpdesk_tag_assignment_res_users_rel_res_users_id_fkey FOREIGN KEY (res_users_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_tag_assignment
    ADD CONSTRAINT helpdesk_tag_assignment_tag_id_fkey FOREIGN KEY (tag_id) REFERENCES helpdesk_tag(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_tag_assignment
    ADD CONSTRAINT helpdesk_tag_assignment_team_id_fkey FOREIGN KEY (team_id) REFERENCES helpdesk_team(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_tag_helpdesk_ticket_rel
    ADD CONSTRAINT helpdesk_tag_helpdesk_ticket_rel_helpdesk_tag_id_fkey FOREIGN KEY (helpdesk_tag_id) REFERENCES helpdesk_tag(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_tag_helpdesk_ticket_rel
    ADD CONSTRAINT helpdesk_tag_helpdesk_ticket_rel_helpdesk_ticket_id_fkey FOREIGN KEY (helpdesk_ticket_id) REFERENCES helpdesk_ticket(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_team
    ADD CONSTRAINT helpdesk_team_alias_id_fkey FOREIGN KEY (alias_id) REFERENCES mail_alias(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY helpdesk_team_attachment_ids_rel
    ADD CONSTRAINT helpdesk_team_attachment_ids_rel_helpdesk_team_id_fkey FOREIGN KEY (helpdesk_team_id) REFERENCES helpdesk_team(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_team_attachment_ids_rel
    ADD CONSTRAINT helpdesk_team_attachment_ids_rel_ir_attachment_id_fkey FOREIGN KEY (ir_attachment_id) REFERENCES ir_attachment(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_team
    ADD CONSTRAINT helpdesk_team_company_id_fkey FOREIGN KEY (company_id) REFERENCES res_company(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY helpdesk_team_follower_rel
    ADD CONSTRAINT helpdesk_team_follower_rel_res_id_fkey FOREIGN KEY (res_id) REFERENCES helpdesk_team(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_team_follower_rel
    ADD CONSTRAINT helpdesk_team_follower_rel_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_team_from_stage_rel
    ADD CONSTRAINT helpdesk_team_from_stage_rel_stage_id_fkey FOREIGN KEY (stage_id) REFERENCES helpdesk_stage(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_team_from_stage_rel
    ADD CONSTRAINT helpdesk_team_from_stage_rel_team_id_fkey FOREIGN KEY (team_id) REFERENCES helpdesk_team(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_team_message_attachment_ids_rel
    ADD CONSTRAINT helpdesk_team_message_attachment_ids_rel_helpdesk_team_e9a72549 FOREIGN KEY (helpdesk_team_message_id) REFERENCES helpdesk_team_message(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_team_message_attachment_ids_rel
    ADD CONSTRAINT helpdesk_team_message_attachment_ids_rel_ir_attachment_id_fkey FOREIGN KEY (ir_attachment_id) REFERENCES ir_attachment(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_team_message
    ADD CONSTRAINT helpdesk_team_message_author_id_fkey FOREIGN KEY (author_id) REFERENCES res_users(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY helpdesk_team_message
    ADD CONSTRAINT helpdesk_team_message_partner_id_fkey FOREIGN KEY (partner_id) REFERENCES res_partner(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY helpdesk_team_message
    ADD CONSTRAINT helpdesk_team_message_res_id_fkey FOREIGN KEY (res_id) REFERENCES helpdesk_team(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_team_res_users_rel
    ADD CONSTRAINT helpdesk_team_res_users_rel_helpdesk_team_id_fkey FOREIGN KEY (helpdesk_team_id) REFERENCES helpdesk_team(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_team_res_users_rel
    ADD CONSTRAINT helpdesk_team_res_users_rel_res_users_id_fkey FOREIGN KEY (res_users_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_team
    ADD CONSTRAINT helpdesk_team_resource_calendar_id_fkey FOREIGN KEY (resource_calendar_id) REFERENCES resource_calendar(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY helpdesk_team
    ADD CONSTRAINT helpdesk_team_to_stage_id_fkey FOREIGN KEY (to_stage_id) REFERENCES helpdesk_stage(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY helpdesk_ticket_activity
    ADD CONSTRAINT helpdesk_ticket_activity_activity_type_id_fkey FOREIGN KEY (activity_type_id) REFERENCES mail_activity_type(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY helpdesk_ticket_activity
    ADD CONSTRAINT helpdesk_ticket_activity_res_id_fkey FOREIGN KEY (res_id) REFERENCES helpdesk_ticket(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_ticket_activity
    ADD CONSTRAINT helpdesk_ticket_activity_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_ticket_attachment_ids_rel
    ADD CONSTRAINT helpdesk_ticket_attachment_ids_rel_helpdesk_ticket_id_fkey FOREIGN KEY (helpdesk_ticket_id) REFERENCES helpdesk_ticket(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_ticket_attachment_ids_rel
    ADD CONSTRAINT helpdesk_ticket_attachment_ids_rel_ir_attachment_id_fkey FOREIGN KEY (ir_attachment_id) REFERENCES ir_attachment(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_ticket
    ADD CONSTRAINT helpdesk_ticket_company_id_fkey FOREIGN KEY (company_id) REFERENCES res_company(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY helpdesk_ticket_follower_rel
    ADD CONSTRAINT helpdesk_ticket_follower_rel_res_id_fkey FOREIGN KEY (res_id) REFERENCES helpdesk_ticket(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_ticket_follower_rel
    ADD CONSTRAINT helpdesk_ticket_follower_rel_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_ticket_message_attachment_ids_rel
    ADD CONSTRAINT helpdesk_ticket_message_attachment_ids_rel_helpdesk_ti_c8b11049 FOREIGN KEY (helpdesk_ticket_message_id) REFERENCES helpdesk_ticket_message(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_ticket_message_attachment_ids_rel
    ADD CONSTRAINT helpdesk_ticket_message_attachment_ids_rel_ir_attachme_609a6131 FOREIGN KEY (ir_attachment_id) REFERENCES ir_attachment(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_ticket_message
    ADD CONSTRAINT helpdesk_ticket_message_author_id_fkey FOREIGN KEY (author_id) REFERENCES res_users(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY helpdesk_ticket_message
    ADD CONSTRAINT helpdesk_ticket_message_partner_id_fkey FOREIGN KEY (partner_id) REFERENCES res_partner(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY helpdesk_ticket_message
    ADD CONSTRAINT helpdesk_ticket_message_res_id_fkey FOREIGN KEY (res_id) REFERENCES helpdesk_ticket(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY helpdesk_ticket
    ADD CONSTRAINT helpdesk_ticket_partner_id_fkey FOREIGN KEY (partner_id) REFERENCES res_partner(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY helpdesk_ticket
    ADD CONSTRAINT helpdesk_ticket_stage_id_fkey FOREIGN KEY (stage_id) REFERENCES helpdesk_stage(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY helpdesk_ticket
    ADD CONSTRAINT helpdesk_ticket_team_id_fkey FOREIGN KEY (team_id) REFERENCES helpdesk_team(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY helpdesk_ticket
    ADD CONSTRAINT helpdesk_ticket_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY ir_act_server
    ADD CONSTRAINT ir_act_server_binding_model_id_fkey FOREIGN KEY (binding_model_id) REFERENCES ir_model(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_act_server_group_rel
    ADD CONSTRAINT ir_act_server_group_rel_act_id_fkey FOREIGN KEY (act_id) REFERENCES ir_act_server(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_act_server_group_rel
    ADD CONSTRAINT ir_act_server_group_rel_gid_fkey FOREIGN KEY (gid) REFERENCES res_groups(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_act_server
    ADD CONSTRAINT ir_act_server_model_id_fkey FOREIGN KEY (model_id) REFERENCES ir_model(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_act_window
    ADD CONSTRAINT ir_act_window_search_view_id_fkey FOREIGN KEY (search_view_id) REFERENCES ir_ui_view(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY ir_act_window
    ADD CONSTRAINT ir_act_window_view_id_fkey FOREIGN KEY (view_id) REFERENCES ir_ui_view(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY ir_cron_trigger
    ADD CONSTRAINT ir_cron_trigger_cron_id_fkey FOREIGN KEY (cron_id) REFERENCES ir_cron(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_deletion
    ADD CONSTRAINT ir_deletion_job_id_fkey FOREIGN KEY (job_id) REFERENCES ir_job(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_deletion_record
    ADD CONSTRAINT ir_deletion_record_deletion_id_fkey FOREIGN KEY (deletion_id) REFERENCES ir_deletion(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_filters
    ADD CONSTRAINT ir_filters_company_id_fkey FOREIGN KEY (company_id) REFERENCES res_company(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_filters_res_users_rel
    ADD CONSTRAINT ir_filters_res_users_rel_filter_id_fkey FOREIGN KEY (filter_id) REFERENCES ir_filters(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_filters_res_users_rel
    ADD CONSTRAINT ir_filters_res_users_rel_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_filters
    ADD CONSTRAINT ir_filters_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_job_activity
    ADD CONSTRAINT ir_job_activity_activity_type_id_fkey FOREIGN KEY (activity_type_id) REFERENCES mail_activity_type(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY ir_job_activity
    ADD CONSTRAINT ir_job_activity_res_id_fkey FOREIGN KEY (res_id) REFERENCES ir_job(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_job_activity
    ADD CONSTRAINT ir_job_activity_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_job
    ADD CONSTRAINT ir_job_cron_id_fkey FOREIGN KEY (cron_id) REFERENCES ir_cron(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_job
    ADD CONSTRAINT ir_job_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_mail_server
    ADD CONSTRAINT ir_mail_server_permission_id_fkey FOREIGN KEY (permission_id) REFERENCES mail_permission(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY ir_mail_server
    ADD CONSTRAINT ir_mail_server_provider_id_fkey FOREIGN KEY (provider_id) REFERENCES mail_provider(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY ir_model_access
    ADD CONSTRAINT ir_model_access_group_id_fkey FOREIGN KEY (group_id) REFERENCES res_groups(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY ir_model_access
    ADD CONSTRAINT ir_model_access_model_id_fkey FOREIGN KEY (model_id) REFERENCES ir_model(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_notice_attachment_ids_rel
    ADD CONSTRAINT ir_notice_attachment_ids_rel_ir_attachment_id_fkey FOREIGN KEY (ir_attachment_id) REFERENCES ir_attachment(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_notice_attachment_ids_rel
    ADD CONSTRAINT ir_notice_attachment_ids_rel_ir_notice_id_fkey FOREIGN KEY (ir_notice_id) REFERENCES ir_notice(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_notice_follower_rel
    ADD CONSTRAINT ir_notice_follower_rel_res_id_fkey FOREIGN KEY (res_id) REFERENCES ir_notice(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_notice_follower_rel
    ADD CONSTRAINT ir_notice_follower_rel_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_notice_message_attachment_ids_rel
    ADD CONSTRAINT ir_notice_message_attachment_ids_rel_ir_attachment_id_fkey FOREIGN KEY (ir_attachment_id) REFERENCES ir_attachment(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_notice_message_attachment_ids_rel
    ADD CONSTRAINT ir_notice_message_attachment_ids_rel_ir_notice_message_id_fkey FOREIGN KEY (ir_notice_message_id) REFERENCES ir_notice_message(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_notice_message
    ADD CONSTRAINT ir_notice_message_author_id_fkey FOREIGN KEY (author_id) REFERENCES res_users(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY ir_notice_message
    ADD CONSTRAINT ir_notice_message_partner_id_fkey FOREIGN KEY (partner_id) REFERENCES res_partner(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY ir_notice_message
    ADD CONSTRAINT ir_notice_message_res_id_fkey FOREIGN KEY (res_id) REFERENCES ir_notice(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_printer
    ADD CONSTRAINT ir_printer_company_id_fkey FOREIGN KEY (company_id) REFERENCES res_company(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_printer_job
    ADD CONSTRAINT ir_printer_job_document_id_fkey FOREIGN KEY (document_id) REFERENCES ir_attachment(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY ir_printer_job
    ADD CONSTRAINT ir_printer_job_printer_id_fkey FOREIGN KEY (printer_id) REFERENCES ir_printer(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_printer_res_users_rel
    ADD CONSTRAINT ir_printer_res_users_rel_printer_id_fkey FOREIGN KEY (printer_id) REFERENCES ir_printer(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_printer_res_users_rel
    ADD CONSTRAINT ir_printer_res_users_rel_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_printer
    ADD CONSTRAINT ir_printer_station_user_id_fkey FOREIGN KEY (station_user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_rule
    ADD CONSTRAINT ir_rule_model_id_fkey FOREIGN KEY (model_id) REFERENCES ir_model(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_sequence
    ADD CONSTRAINT ir_sequence_company_id_fkey FOREIGN KEY (company_id) REFERENCES res_company(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY ir_setting
    ADD CONSTRAINT ir_setting_company_id_fkey FOREIGN KEY (company_id) REFERENCES res_company(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_setting
    ADD CONSTRAINT ir_setting_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_ui_menu_group_rel
    ADD CONSTRAINT ir_ui_menu_group_rel_gid_fkey FOREIGN KEY (gid) REFERENCES res_groups(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_ui_menu_group_rel
    ADD CONSTRAINT ir_ui_menu_group_rel_menu_id_fkey FOREIGN KEY (menu_id) REFERENCES ir_ui_menu(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY ir_ui_menu
    ADD CONSTRAINT ir_ui_menu_parent_id_fkey FOREIGN KEY (parent_id) REFERENCES ir_ui_menu(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY ir_ui_view
    ADD CONSTRAINT ir_ui_view_inherit_id_fkey FOREIGN KEY (inherit_id) REFERENCES ir_ui_view(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY loyalty_card
    ADD CONSTRAINT loyalty_card_partner_id_fkey FOREIGN KEY (partner_id) REFERENCES res_partner(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY mail_alias
    ADD CONSTRAINT mail_alias_company_id_fkey FOREIGN KEY (company_id) REFERENCES res_company(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY mail_mail
    ADD CONSTRAINT mail_mail_author_id_fkey FOREIGN KEY (author_id) REFERENCES res_users(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY mail_mail
    ADD CONSTRAINT mail_mail_mailbox_id_fkey FOREIGN KEY (mailbox_id) REFERENCES mail_mailbox(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY mail_mail
    ADD CONSTRAINT mail_mail_partner_id_fkey FOREIGN KEY (partner_id) REFERENCES res_partner(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY mail_mail
    ADD CONSTRAINT mail_mail_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY mail_mailbox
    ADD CONSTRAINT mail_mailbox_permission_id_fkey FOREIGN KEY (permission_id) REFERENCES mail_permission(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY mail_mailbox
    ADD CONSTRAINT mail_mailbox_server_id_fkey FOREIGN KEY (server_id) REFERENCES ir_mail_server(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY mail_mailbox
    ADD CONSTRAINT mail_mailbox_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY mail_notification
    ADD CONSTRAINT mail_notification_author_id_fkey FOREIGN KEY (author_id) REFERENCES res_users(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY mail_notification
    ADD CONSTRAINT mail_notification_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY mail_permission
    ADD CONSTRAINT mail_permission_provider_id_fkey FOREIGN KEY (provider_id) REFERENCES mail_provider(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY mail_permission
    ADD CONSTRAINT mail_permission_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY mail_received_attachment_ids_rel
    ADD CONSTRAINT mail_received_attachment_ids_rel_ir_attachment_id_fkey FOREIGN KEY (ir_attachment_id) REFERENCES ir_attachment(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY mail_received_attachment_ids_rel
    ADD CONSTRAINT mail_received_attachment_ids_rel_mail_received_id_fkey FOREIGN KEY (mail_received_id) REFERENCES mail_received(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY mail_received
    ADD CONSTRAINT mail_received_sorter_id_fkey FOREIGN KEY (sorter_id) REFERENCES res_users(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY mail_template_other
    ADD CONSTRAINT mail_template_other_template_id_fkey FOREIGN KEY (template_id) REFERENCES mail_template(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_project_activity
    ADD CONSTRAINT project_project_activity_activity_type_id_fkey FOREIGN KEY (activity_type_id) REFERENCES mail_activity_type(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY project_project_activity
    ADD CONSTRAINT project_project_activity_res_id_fkey FOREIGN KEY (res_id) REFERENCES project_project(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_project_activity
    ADD CONSTRAINT project_project_activity_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_project_attachment_ids_rel
    ADD CONSTRAINT project_project_attachment_ids_rel_ir_attachment_id_fkey FOREIGN KEY (ir_attachment_id) REFERENCES ir_attachment(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_project_attachment_ids_rel
    ADD CONSTRAINT project_project_attachment_ids_rel_project_project_id_fkey FOREIGN KEY (project_project_id) REFERENCES project_project(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_project
    ADD CONSTRAINT project_project_company_id_fkey FOREIGN KEY (company_id) REFERENCES res_company(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY project_project_follower_rel
    ADD CONSTRAINT project_project_follower_rel_res_id_fkey FOREIGN KEY (res_id) REFERENCES project_project(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_project_follower_rel
    ADD CONSTRAINT project_project_follower_rel_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_project_message_attachment_ids_rel
    ADD CONSTRAINT project_project_message_attachment_ids_rel_ir_attachme_0feb18d2 FOREIGN KEY (ir_attachment_id) REFERENCES ir_attachment(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_project_message_attachment_ids_rel
    ADD CONSTRAINT project_project_message_attachment_ids_rel_project_pro_f0c9f31a FOREIGN KEY (project_project_message_id) REFERENCES project_project_message(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_project_message
    ADD CONSTRAINT project_project_message_author_id_fkey FOREIGN KEY (author_id) REFERENCES res_users(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY project_project_message
    ADD CONSTRAINT project_project_message_partner_id_fkey FOREIGN KEY (partner_id) REFERENCES res_partner(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY project_project_message
    ADD CONSTRAINT project_project_message_res_id_fkey FOREIGN KEY (res_id) REFERENCES project_project(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_project
    ADD CONSTRAINT project_project_partner_id_fkey FOREIGN KEY (partner_id) REFERENCES res_partner(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY project_project_project_tags_rel
    ADD CONSTRAINT project_project_project_tags_rel_project_project_id_fkey FOREIGN KEY (project_project_id) REFERENCES project_project(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_project_project_tags_rel
    ADD CONSTRAINT project_project_project_tags_rel_project_tags_id_fkey FOREIGN KEY (project_tags_id) REFERENCES project_tags(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_project_project_task_type_rel
    ADD CONSTRAINT project_project_project_task_type_rel_project_project_id_fkey FOREIGN KEY (project_project_id) REFERENCES project_project(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_project_project_task_type_rel
    ADD CONSTRAINT project_project_project_task_type_rel_project_task_type_id_fkey FOREIGN KEY (project_task_type_id) REFERENCES project_task_type(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_project_res_users_rel
    ADD CONSTRAINT project_project_res_users_rel_project_project_id_fkey FOREIGN KEY (project_project_id) REFERENCES project_project(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_project_res_users_rel
    ADD CONSTRAINT project_project_res_users_rel_res_users_id_fkey FOREIGN KEY (res_users_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_project
    ADD CONSTRAINT project_project_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY project_tags_project_task_rel
    ADD CONSTRAINT project_tags_project_task_rel_project_tags_id_fkey FOREIGN KEY (project_tags_id) REFERENCES project_tags(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_tags_project_task_rel
    ADD CONSTRAINT project_tags_project_task_rel_project_task_id_fkey FOREIGN KEY (project_task_id) REFERENCES project_task(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_task_activity
    ADD CONSTRAINT project_task_activity_activity_type_id_fkey FOREIGN KEY (activity_type_id) REFERENCES mail_activity_type(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY project_task_activity
    ADD CONSTRAINT project_task_activity_res_id_fkey FOREIGN KEY (res_id) REFERENCES project_task(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_task_activity
    ADD CONSTRAINT project_task_activity_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_task_attachment_ids_rel
    ADD CONSTRAINT project_task_attachment_ids_rel_ir_attachment_id_fkey FOREIGN KEY (ir_attachment_id) REFERENCES ir_attachment(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_task_attachment_ids_rel
    ADD CONSTRAINT project_task_attachment_ids_rel_project_task_id_fkey FOREIGN KEY (project_task_id) REFERENCES project_task(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_task
    ADD CONSTRAINT project_task_company_id_fkey FOREIGN KEY (company_id) REFERENCES res_company(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY project_task
    ADD CONSTRAINT project_task_displayed_image_id_fkey FOREIGN KEY (displayed_image_id) REFERENCES ir_attachment(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY project_task_follower_rel
    ADD CONSTRAINT project_task_follower_rel_res_id_fkey FOREIGN KEY (res_id) REFERENCES project_task(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_task_follower_rel
    ADD CONSTRAINT project_task_follower_rel_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_task_message_attachment_ids_rel
    ADD CONSTRAINT project_task_message_attachment_ids_rel_ir_attachment_id_fkey FOREIGN KEY (ir_attachment_id) REFERENCES ir_attachment(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_task_message_attachment_ids_rel
    ADD CONSTRAINT project_task_message_attachment_ids_rel_project_task_m_45b0e818 FOREIGN KEY (project_task_message_id) REFERENCES project_task_message(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_task_message
    ADD CONSTRAINT project_task_message_author_id_fkey FOREIGN KEY (author_id) REFERENCES res_users(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY project_task_message
    ADD CONSTRAINT project_task_message_partner_id_fkey FOREIGN KEY (partner_id) REFERENCES res_partner(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY project_task_message
    ADD CONSTRAINT project_task_message_res_id_fkey FOREIGN KEY (res_id) REFERENCES project_task(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_task
    ADD CONSTRAINT project_task_parent_id_fkey FOREIGN KEY (parent_id) REFERENCES project_task(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_task
    ADD CONSTRAINT project_task_partner_id_fkey FOREIGN KEY (partner_id) REFERENCES res_partner(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY project_task
    ADD CONSTRAINT project_task_project_id_fkey FOREIGN KEY (project_id) REFERENCES project_project(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_task_res_users_rel
    ADD CONSTRAINT project_task_res_users_rel_project_task_id_fkey FOREIGN KEY (project_task_id) REFERENCES project_task(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_task_res_users_rel
    ADD CONSTRAINT project_task_res_users_rel_res_users_id_fkey FOREIGN KEY (res_users_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY project_task
    ADD CONSTRAINT project_task_stage_id_fkey FOREIGN KEY (stage_id) REFERENCES project_task_type(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY rel_server_actions
    ADD CONSTRAINT rel_server_actions_action_id_fkey FOREIGN KEY (action_id) REFERENCES ir_act_server(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY rel_server_actions
    ADD CONSTRAINT rel_server_actions_server_id_fkey FOREIGN KEY (server_id) REFERENCES ir_act_server(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_company_background
    ADD CONSTRAINT res_company_background_company_id_fkey FOREIGN KEY (company_id) REFERENCES res_company(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_company_background
    ADD CONSTRAINT res_company_background_image_fkey FOREIGN KEY (image) REFERENCES ir_attachment(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY res_company
    ADD CONSTRAINT res_company_currency_id_fkey FOREIGN KEY (currency_id) REFERENCES res_currency(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY res_company
    ADD CONSTRAINT res_company_logo_fkey FOREIGN KEY (logo) REFERENCES ir_attachment(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY res_company
    ADD CONSTRAINT res_company_parent_id_fkey FOREIGN KEY (parent_id) REFERENCES res_company(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY res_company
    ADD CONSTRAINT res_company_partner_id_fkey FOREIGN KEY (partner_id) REFERENCES res_partner(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY res_company
    ADD CONSTRAINT res_company_resource_calendar_id_fkey FOREIGN KEY (resource_calendar_id) REFERENCES resource_calendar(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY res_company_users_rel
    ADD CONSTRAINT res_company_users_rel_cid_fkey FOREIGN KEY (cid) REFERENCES res_company(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_company_users_rel
    ADD CONSTRAINT res_company_users_rel_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_country_state
    ADD CONSTRAINT res_country_state_country_id_fkey FOREIGN KEY (country_id) REFERENCES res_country(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_currency_rate
    ADD CONSTRAINT res_currency_rate_company_id_fkey FOREIGN KEY (company_id) REFERENCES res_company(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY res_currency_rate
    ADD CONSTRAINT res_currency_rate_currency_id_fkey FOREIGN KEY (currency_id) REFERENCES res_currency(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_groups_implied_rel
    ADD CONSTRAINT res_groups_implied_rel_gid_fkey FOREIGN KEY (gid) REFERENCES res_groups(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_groups_implied_rel
    ADD CONSTRAINT res_groups_implied_rel_hid_fkey FOREIGN KEY (hid) REFERENCES res_groups(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_groups_limit_company_rel
    ADD CONSTRAINT res_groups_limit_company_rel_company_id_fkey FOREIGN KEY (company_id) REFERENCES res_company(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_groups_limit_company_rel
    ADD CONSTRAINT res_groups_limit_company_rel_limit_id_fkey FOREIGN KEY (limit_id) REFERENCES res_groups_limit(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_groups_limit
    ADD CONSTRAINT res_groups_limit_group_id_fkey FOREIGN KEY (group_id) REFERENCES res_groups(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_groups_limit
    ADD CONSTRAINT res_groups_limit_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_groups
    ADD CONSTRAINT res_groups_privilege_id_fkey FOREIGN KEY (privilege_id) REFERENCES res_groups_privilege(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY res_groups_users_rel
    ADD CONSTRAINT res_groups_users_rel_gid_fkey FOREIGN KEY (gid) REFERENCES res_groups(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_groups_users_rel
    ADD CONSTRAINT res_groups_users_rel_uid_fkey FOREIGN KEY (uid) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_partner_activity
    ADD CONSTRAINT res_partner_activity_activity_type_id_fkey FOREIGN KEY (activity_type_id) REFERENCES mail_activity_type(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY res_partner_activity
    ADD CONSTRAINT res_partner_activity_res_id_fkey FOREIGN KEY (res_id) REFERENCES res_partner(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_partner_activity
    ADD CONSTRAINT res_partner_activity_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_partner_attachment_ids_rel
    ADD CONSTRAINT res_partner_attachment_ids_rel_ir_attachment_id_fkey FOREIGN KEY (ir_attachment_id) REFERENCES ir_attachment(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_partner_attachment_ids_rel
    ADD CONSTRAINT res_partner_attachment_ids_rel_res_partner_id_fkey FOREIGN KEY (res_partner_id) REFERENCES res_partner(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_partner_company_rel
    ADD CONSTRAINT res_partner_company_rel_company_id_fkey FOREIGN KEY (company_id) REFERENCES res_company(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_partner_company_rel
    ADD CONSTRAINT res_partner_company_rel_partner_id_fkey FOREIGN KEY (partner_id) REFERENCES res_partner(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_partner
    ADD CONSTRAINT res_partner_country_id_fkey FOREIGN KEY (country_id) REFERENCES res_country(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY res_partner_follower_rel
    ADD CONSTRAINT res_partner_follower_rel_res_id_fkey FOREIGN KEY (res_id) REFERENCES res_partner(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_partner_follower_rel
    ADD CONSTRAINT res_partner_follower_rel_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_partner
    ADD CONSTRAINT res_partner_image_1920_fkey FOREIGN KEY (image_1920) REFERENCES ir_attachment(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY res_partner_message_attachment_ids_rel
    ADD CONSTRAINT res_partner_message_attachment_ids_rel_ir_attachment_id_fkey FOREIGN KEY (ir_attachment_id) REFERENCES ir_attachment(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_partner_message_attachment_ids_rel
    ADD CONSTRAINT res_partner_message_attachment_ids_rel_res_partner_mes_0984035e FOREIGN KEY (res_partner_message_id) REFERENCES res_partner_message(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_partner_message
    ADD CONSTRAINT res_partner_message_author_id_fkey FOREIGN KEY (author_id) REFERENCES res_users(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY res_partner_message
    ADD CONSTRAINT res_partner_message_partner_id_fkey FOREIGN KEY (partner_id) REFERENCES res_partner(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY res_partner_message
    ADD CONSTRAINT res_partner_message_res_id_fkey FOREIGN KEY (res_id) REFERENCES res_partner(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_partner
    ADD CONSTRAINT res_partner_parent_id_fkey FOREIGN KEY (parent_id) REFERENCES res_partner(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY res_partner_res_partner_tag_rel
    ADD CONSTRAINT res_partner_res_partner_tag_rel_res_partner_id_fkey FOREIGN KEY (res_partner_id) REFERENCES res_partner(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_partner_res_partner_tag_rel
    ADD CONSTRAINT res_partner_res_partner_tag_rel_res_partner_tag_id_fkey FOREIGN KEY (res_partner_tag_id) REFERENCES res_partner_tag(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_partner
    ADD CONSTRAINT res_partner_state_id_fkey FOREIGN KEY (state_id) REFERENCES res_country_state(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY res_users_agent_app
    ADD CONSTRAINT res_users_agent_app_agent_id_fkey FOREIGN KEY (agent_id) REFERENCES res_users_agent(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_users_agent_deed
    ADD CONSTRAINT res_users_agent_deed_agent_id_fkey FOREIGN KEY (agent_id) REFERENCES res_users_agent(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_users_agent
    ADD CONSTRAINT res_users_agent_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_users_apikeys
    ADD CONSTRAINT res_users_apikeys_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_users
    ADD CONSTRAINT res_users_company_id_fkey FOREIGN KEY (company_id) REFERENCES res_company(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY res_users_history
    ADD CONSTRAINT res_users_history_by_id_fkey FOREIGN KEY (by_id) REFERENCES res_users(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY res_users_history
    ADD CONSTRAINT res_users_history_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_users
    ADD CONSTRAINT res_users_partner_id_fkey FOREIGN KEY (partner_id) REFERENCES res_partner(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY res_users_passkey
    ADD CONSTRAINT res_users_passkey_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_users_password_link
    ADD CONSTRAINT res_users_password_link_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_users_session
    ADD CONSTRAINT res_users_session_device_id_fkey FOREIGN KEY (device_id) REFERENCES res_users_session(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY res_users_session
    ADD CONSTRAINT res_users_session_passkey_id_fkey FOREIGN KEY (passkey_id) REFERENCES res_users_passkey(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY res_users_session
    ADD CONSTRAINT res_users_session_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY res_users_twofactor
    ADD CONSTRAINT res_users_twofactor_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY resource_calendar_attendance
    ADD CONSTRAINT resource_calendar_attendance_calendar_id_fkey FOREIGN KEY (calendar_id) REFERENCES resource_calendar(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY resource_calendar
    ADD CONSTRAINT resource_calendar_company_id_fkey FOREIGN KEY (company_id) REFERENCES res_company(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY resource_calendar_leaves
    ADD CONSTRAINT resource_calendar_leaves_calendar_id_fkey FOREIGN KEY (calendar_id) REFERENCES resource_calendar(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY rule_group_forbid_rel
    ADD CONSTRAINT rule_group_forbid_rel_group_id_fkey FOREIGN KEY (group_id) REFERENCES res_groups(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY rule_group_forbid_rel
    ADD CONSTRAINT rule_group_forbid_rel_rule_group_id_fkey FOREIGN KEY (rule_group_id) REFERENCES ir_rule(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY rule_group_rel
    ADD CONSTRAINT rule_group_rel_group_id_fkey FOREIGN KEY (group_id) REFERENCES res_groups(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY rule_group_rel
    ADD CONSTRAINT rule_group_rel_rule_group_id_fkey FOREIGN KEY (rule_group_id) REFERENCES ir_rule(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY rule_group_remove_rel
    ADD CONSTRAINT rule_group_remove_rel_group_id_fkey FOREIGN KEY (group_id) REFERENCES res_groups(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY rule_group_remove_rel
    ADD CONSTRAINT rule_group_remove_rel_rule_group_id_fkey FOREIGN KEY (rule_group_id) REFERENCES ir_rule(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY sale_order_activity
    ADD CONSTRAINT sale_order_activity_activity_type_id_fkey FOREIGN KEY (activity_type_id) REFERENCES mail_activity_type(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY sale_order_activity
    ADD CONSTRAINT sale_order_activity_res_id_fkey FOREIGN KEY (res_id) REFERENCES sale_order(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY sale_order_activity
    ADD CONSTRAINT sale_order_activity_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY sale_order_attachment_ids_rel
    ADD CONSTRAINT sale_order_attachment_ids_rel_ir_attachment_id_fkey FOREIGN KEY (ir_attachment_id) REFERENCES ir_attachment(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY sale_order_attachment_ids_rel
    ADD CONSTRAINT sale_order_attachment_ids_rel_sale_order_id_fkey FOREIGN KEY (sale_order_id) REFERENCES sale_order(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY sale_order
    ADD CONSTRAINT sale_order_company_id_fkey FOREIGN KEY (company_id) REFERENCES res_company(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY sale_order_follower_rel
    ADD CONSTRAINT sale_order_follower_rel_res_id_fkey FOREIGN KEY (res_id) REFERENCES sale_order(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY sale_order_follower_rel
    ADD CONSTRAINT sale_order_follower_rel_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY sale_order_line
    ADD CONSTRAINT sale_order_line_order_id_fkey FOREIGN KEY (order_id) REFERENCES sale_order(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY sale_order_message_attachment_ids_rel
    ADD CONSTRAINT sale_order_message_attachment_ids_rel_ir_attachment_id_fkey FOREIGN KEY (ir_attachment_id) REFERENCES ir_attachment(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY sale_order_message_attachment_ids_rel
    ADD CONSTRAINT sale_order_message_attachment_ids_rel_sale_order_messa_865bdbb9 FOREIGN KEY (sale_order_message_id) REFERENCES sale_order_message(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY sale_order_message
    ADD CONSTRAINT sale_order_message_author_id_fkey FOREIGN KEY (author_id) REFERENCES res_users(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY sale_order_message
    ADD CONSTRAINT sale_order_message_partner_id_fkey FOREIGN KEY (partner_id) REFERENCES res_partner(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY sale_order_message
    ADD CONSTRAINT sale_order_message_res_id_fkey FOREIGN KEY (res_id) REFERENCES sale_order(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY sale_order
    ADD CONSTRAINT sale_order_partner_id_fkey FOREIGN KEY (partner_id) REFERENCES res_partner(id) ON DELETE RESTRICT NOT VALID;
ALTER TABLE ONLY sale_order
    ADD CONSTRAINT sale_order_user_id_fkey FOREIGN KEY (user_id) REFERENCES res_users(id) ON DELETE SET NULL NOT VALID;
ALTER TABLE ONLY task_dependencies_rel
    ADD CONSTRAINT task_dependencies_rel_depends_on_id_fkey FOREIGN KEY (depends_on_id) REFERENCES project_task(id) ON DELETE CASCADE NOT VALID;
ALTER TABLE ONLY task_dependencies_rel
    ADD CONSTRAINT task_dependencies_rel_task_id_fkey FOREIGN KEY (task_id) REFERENCES project_task(id) ON DELETE CASCADE NOT VALID;
